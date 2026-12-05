//===- RecordDrivenLowering.cpp - GEMMs lowered from records alone ---------===//
//
// See Systolic/RecordDrivenLowering.h. The lowering of a GEMM from its record: its gates,
// its plan, and what is emitted in which order, by the record's formulas or by its tables.
// How each step is emitted is MatmulTileLowering.cpp's: this file makes no operation of the
// affine, arith or memref dialects and looks up no symbol, and it does not see the affine
// recognizer. Both boundaries are a test (test/Systolic/architecture_layering.mlir).
//
//===----------------------------------------------------------------------===//

#include "Systolic/RecordDrivenLowering.h"

#include "Systolic/DynamicExtentLowering.h"
#include "Systolic/DynamicGemmJit.h"
#include "Systolic/FrontendHandoff.h"
#include "Systolic/MatmulTileLowering.h"
#include "Systolic/NestRecordLowering.h"

#include "mlir/Dialect/Bufferization/IR/Bufferization.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/IR/Builders.h"
#include "mlir/Interfaces/DataLayoutInterfaces.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/Support/raw_ostream.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

using namespace mlir;
using namespace mlir::systolic;

namespace {

/// One run of the lowering from records. The options are members under the names the
/// passes give them.
struct RecordDriven : RecordDrivenOptions {
  RecordDriven(ModuleOp module, const RecordDrivenOptions &options, int64_t &nextGemmIndex)
      : RecordDrivenOptions(options), theModule(module), nextGemmIndex(nextGemmIndex) {}

  ModuleOp theModule;
  /// The systolic.gemm index the next GEMM lowered through a plan gets: the caller's.
  int64_t &nextGemmIndex;
  /// The front end's hand-off, or null: with it, a nest it does not accept is left.
  const FrontendHandoff *handoff = nullptr;
  /// dynamic-strategy=orcjit-hetero: how many GEMMs were lowered to a call of the runtime, and,
  /// with jit-template-out, the template of each, in order.
  size_t jitCalls = 0;
  std::vector<std::string> jitTemplates;

  ModuleOp getOperation() const { return theModule; }

  /// Stage 3 of docs/GENERALIZED_GEMM_SCOPE.md: the GEMM of a nest, from its record
  /// (Systolic/NestRecordLowering.h). The alias gate, the floating-point policy and the plan
  /// come first; the operands are views of their memrefs by the record's formulas, or matrices
  /// gathered by the tables and C scattered back.
  LogicalResult lowerRecordDriven(const RecordDrivenGemm &g, const SystolicFleet &fleet,
                                  std::string &why, bool &hardError) {
    Operation *anchor = g.anchor;
    const int64_t M = g.M, N = g.N, K = g.K;
    const std::array<std::array<int64_t, 2>, 3> shapeOf = {{{M, K}, {K, N}, {M, N}}};
    Value A = g.operands[0].memref, B = g.operands[1].memref, C = g.operands[2].memref;
    Type elementType = cast<MemRefType>(C.getType()).getElementType();

    for (auto [operand, name] : {std::pair{A, "A"}, std::pair{B, "B"}}) {
      if (!provablyDisjointFromOutput(operand, C, assumeNoAlias)) {
        why = (llvm::Twine(name) +
               " may overlap C; declare the arguments llvm.noalias (C restrict) or pass "
               "assume-no-alias")
                  .str();
        return failure();
      }
    }
    // Experimental: the tables a gathered operand reads its indices from (dp). The nest
    // reads them while it writes C, the packing before the tiles does not: they must not
    // overlap C, which is also what the record assumed.
    for (Value table : g.gatherTables) {
      if (!provablyDisjointFromOutput(table, C, assumeNoAlias)) {
        why = "a gathered index table may overlap C; declare the arguments llvm.noalias (C "
              "restrict) or pass assume-no-alias";
        return failure();
      }
    }
    if (!g.reassoc && !allowFpReassociation) {
      why = "floating-point reassociation is not permitted: the systolic execution sums each "
            "tile from zero and adds the sum to C, a different order of IEEE additions than "
            "the loop's (mark the accumulation reassoc, or pass allow-fp-reassociation)";
      return failure();
    }

    // The plan, its tiles proven an exact partition of the M x N x K box, and how many they are.
    std::optional<SystolicTilePlan> plan;
    size_t regions = 0;
    if (failed(planMatmulTiles(anchor, M, N, K, fleet, sharedReadBytesPerCycle, costModel,
                               operandPath, plan, regions, why, hardError)))
      return failure();

    // ------------------------------------------------------------------
    // Materialize. Every check is done; from here on the nest is replaced.
    // ------------------------------------------------------------------
    OpBuilder builder(anchor);
    Location loc = anchor->getLoc();
    auto asTensor = [&](Value memref, ArrayRef<int64_t> shape, bool writable) -> Value {
      auto ty = RankedTensorType::get(shape, elementType);
      return bufferization::ToTensorOp::create(builder, loc, ty, memref,
                                               /*restrict=*/true, writable);
    };
    auto runTiles = [&](Value aTensor, Value bTensor, Value cTensor) -> Value {
      return emitMatmulTiles(builder, loc, aTensor, bTensor, cTensor, M, N, K, plan, fleet,
                             nextGemmIndex);
    };

    auto packed = [&](unsigned x) -> Value {
      SmallVector<GatherPackDimension, 2> pack;
      for (const DrivenOperand::DrivenGather &one : g.operands[x].pack)
        pack.push_back({one.gathered, one.table, one.zeroExtend, one.coefficient, one.base,
                        one.modScale, one.modulus, one.modBase, one.modCoefficient});
      return materializeGatherPack(builder, loc, g.operands[x].memref, pack, shapeOf[x], elementType);
    };
    if (g.scatter && g.scatterSource.products) {
      // exp/k-scatter: C's address reads K. Every target of (i, j, k) checked at run time;
      // when all are inside, A and B packed, every product by a K = 1 GEMM per k (the plan of
      // M x N x 1), and the products added into C through the two-layer inverse map, bucketed
      // by cell; otherwise the nest as written.
      const RecordDrivenGemm::ScatterSource &src = g.scatterSource;
      std::optional<SystolicTilePlan> productPlan;
      size_t productRegions = 0;
      if (failed(planMatmulTiles(anchor, M, N, 1, fleet, sharedReadBytesPerCycle, costModel, operandPath,
                                 productPlan, productRegions, why, hardError)))
        return failure();
      ScatterRegions scatterRegions =
          beginScatter(builder, loc, src.slice, src.store, src.counterI, src.lowerI, src.counterJ, src.lowerJ, C,
                       {M, N}, src.counterK, src.lowerK, K);
      Value aTensor = asTensor(packed(0), shapeOf[0], /*writable=*/false);
      Value bTensor = asTensor(packed(1), shapeOf[1], /*writable=*/false);
      Value products = materializeProductMatrices(builder, loc, aTensor, bTensor, M, N, K, productPlan, fleet,
                                                  nextGemmIndex, elementType);
      scatterAddByInverseMap(builder, loc, products, scatterRegions.targets, C);
      anchor->moveBefore(scatterRegions.elseBlock->getTerminator());
      if (report)
        anchor->getParentOp()->emitRemark()
            << "GEMM " << M << "x" << N << "x" << K << " of " << g.where << " lowered from its record as "
            << productRegions * K << " exact region(s) (" << g.summary << ")";
      return success();
    }
    if (g.scatter) {
      // exp/general-scatter, Track B: every target checked at run time; when all are inside,
      // A and B packed, the tiles into a zeroed matrix, and its cells added into C through
      // the two-layer inverse map; otherwise the nest as written.
      const RecordDrivenGemm::ScatterSource &src = g.scatterSource;
      const size_t regionCount = regions;
      ScatterRegions scatterRegions = beginScatter(builder, loc, src.slice, src.store, src.counterI, src.lowerI,
                                            src.counterJ, src.lowerJ, C, {M, N});
      Value aTensor = asTensor(packed(0), shapeOf[0], /*writable=*/false);
      Value bTensor = asTensor(packed(1), shapeOf[1], /*writable=*/false);
      Value product = materializeZeroMatrix(builder, loc, {M, N}, elementType);
      Value result = runTiles(aTensor, bTensor, asTensor(product, {M, N}, /*writable=*/true));
      writeBackMatmulResult(builder, loc, result, product);
      scatterAddByInverseMap(builder, loc, product, scatterRegions.targets, C);
      anchor->moveBefore(scatterRegions.elseBlock->getTerminator());
      if (report)
        anchor->getParentOp()->emitRemark()
            << "GEMM " << M << "x" << N << "x" << K << " of " << g.where << " lowered from its record as "
            << regionCount << " exact region(s) (" << g.summary << ")";
      return success();
    }
    if (!g.tables) {
      // The record's formulas: each operand a view of its memref.
      std::array<LogicalOperand, 3> operand;
      for (unsigned x = 0; x < 3; ++x) {
        const DrivenOperand &d = g.operands[x];
        LogicalOperand &o = operand[x];
        o.memref = d.memref;
        // Experimental: a gathered operand, packed into its rows x columns matrix first.
        if (!d.pack.empty())
          o.memref = packed(x);
        const unsigned rank = cast<MemRefType>(o.memref.getType()).getRank();
        o.offsets.assign(rank, 0);
        o.sizes.assign(rank, 1);
        o.strides.assign(rank, 1);
        if (d.explicitView) {
          o.explicitView = true;
          o.roleDim = {-1, -1};
          o.elementOffset = d.elementOffset;
          o.elementStrides = d.elementStrides;
          o.shape = shapeOf[x];
          continue;
        }
        for (auto [dim, dd] : llvm::enumerate(d.dimensions)) {
          if (dd.role < 0) {
            o.offsets[dim] = dd.offset; // no role: one index, plus the batch terms
            continue;
          }
          o.roleDim[dd.role] = dim;
          o.offsets[dim] = dd.offset;
          o.sizes[dim] = shapeOf[x][dd.role];
          o.strides[dim] = dd.scale;
        }
        o.shape = shapeOf[x];
      }
      // A batched GEMM: its batch loops again, around the tiles; an operand that reads a
      // batch loop's counter is viewed at its own slice in every iteration.
      SmallVector<std::array<int64_t, 3>, 2> batchBounds;
      SmallVector<unsigned, 2> batchLoops;
      for (const RecordDrivenGemm::BatchLoop &loop : g.batchLoops) {
        batchLoops.push_back(batchBounds.size());
        batchBounds.push_back({loop.lower, loop.upper, loop.step});
      }
      SmallVector<Value, 2> batchIVs = emitBatchLoops(builder, loc, batchBounds);
      for (unsigned x = 0; x < 3; ++x) {
        if (operand[x].explicitView)
          operand[x].elementBatchCoefficients.assign(g.operands[x].elementBatchCoefficients.begin(),
                                                     g.operands[x].elementBatchCoefficients.end());
        for (const SmallVector<int64_t, 2> &terms : g.operands[x].batchCoefficients)
          operand[x].batchCoefficients.push_back(SmallVector<int64_t>(terms.begin(), terms.end()));
      }
      llvm::DenseMap<AffineMap, Value> applies;
      auto view = [&](const LogicalOperand &o) -> Value {
        return materializeOperandView(builder, loc, o, batchIVs, batchLoops, applies);
      };
      const bool sharedInput = operand[0].sameView(operand[1]);
      Value aTensor = asTensor(view(operand[0]), operand[0].shape, /*writable=*/false);
      Value bTensor = sharedInput ? aTensor
                                  : asTensor(view(operand[1]), operand[1].shape, /*writable=*/false);
      Value cView = view(operand[2]);
      Value cTensor = asTensor(cView, operand[2].shape, /*writable=*/true);
      Value result = runTiles(aTensor, bTensor, cTensor);
      writeBackMatmulResult(builder, loc, result, cView);
    } else {
      // The tables: constant globals of element offsets; A, B and C gathered into matrices,
      // the tiles on those, C scattered back.
      std::array<TableOperand, 3> operand;
      for (unsigned x = 0; x < 3; ++x)
        operand[x] = {g.operands[x].memref, g.operands[x].table, shapeOf[x]};
      TableOperands tables =
          materializeTableOperands(builder, loc, getOperation(), g.where, operand, elementType);
      Value aTensor = asTensor(tables.matrix[0], shapeOf[0], /*writable=*/false);
      Value bTensor = asTensor(tables.matrix[1], shapeOf[1], /*writable=*/false);
      Value cTensor = asTensor(tables.matrix[2], shapeOf[2], /*writable=*/true);
      Value result = runTiles(aTensor, bTensor, cTensor);
      writeBackMatmulResult(builder, loc, result, tables.matrix[2]);
      scatterTableResult(builder, loc, tables);
      // No dealloc: --systolic-runtime-to-llvm's buffer deallocation frees the three matrices
      // (an explicit dealloc of a buffer given to to_tensor is refused there).
    }

    if (report) {
      auto remark = anchor->emitRemark()
                    << "GEMM " << M << "x" << N << "x" << K << " of " << g.where
                    << " lowered from its record as " << regions << " exact region(s) ("
                    << g.summary << ")";
      if (plan)
        remark << " on " << fleet.resources.size()
               << " accelerator(s): makespan = " << plan->optimization.makespan
               << " cycles (read + compute + write), " << plan->blocks.size()
               << " output block(s)";
      // The tiles run once per iteration of the batch loops; the driver reads the count.
      if (!g.batchLoops.empty() && g.repeated)
        remark << ", repeated by " << g.batchLoops.size() << " loop(s); the enclosing loops run it "
               << g.batchTrips << " time(s)";
      else if (!g.batchLoops.empty())
        remark << ", batched: " << g.batchTrips << " batch iteration(s) of " << g.batchLoops.size()
               << " batch loop(s); the enclosing loops run it " << g.batchTrips << " time(s)";
    }
    anchor->erase();
    return success();
  }

  /// A GEMM whose extents are values of the run, from its record
  /// (Systolic/DynamicExtentLowering.h): the alias gate and the floating-point policy as for
  /// every GEMM, the plan of one tile, and the tiles under the run-time test of the record's
  /// guard, at every value of the extents, the nest itself over what they leave and where the
  /// test fails.
  LogicalResult lowerDynamicExtents(const DynamicExtentNest &g, const SystolicFleet &fleet, std::string &why,
                                    bool &hardError) {
    Operation *anchor = g.tiles.anchor;
    Value C = g.tiles.memref[2];
    for (auto [operand, name] : {std::pair{g.tiles.memref[0], "A"}, std::pair{g.tiles.memref[1], "B"}})
      if (!provablyDisjointFromOutput(operand, C, assumeNoAlias)) {
        why = (llvm::Twine(name) +
               " may overlap C; declare the arguments llvm.noalias (C restrict) or pass assume-no-alias")
                  .str();
        return failure();
      }
    if (!g.reassoc && !allowFpReassociation) {
      why = "floating-point reassociation is not permitted: the systolic execution sums each "
            "tile from zero and adds the sum to C, a different order of IEEE additions than "
            "the loop's (mark the accumulation reassoc, or pass allow-fp-reassociation)";
      return failure();
    }
    if (dynamicStrategy == kDynamicStrategyOrcJitHetero)
      return lowerDynamicExtentsAtRunTime(g, fleet, why, hardError);
    std::optional<SystolicTilePlan> plan;
    size_t regions = 0;
    if (failed(planMatmulTiles(anchor, dynamicTile, dynamicTile, dynamicTile, fleet, sharedReadBytesPerCycle,
                               costModel, operandPath, plan, regions, why, hardError)))
      return failure();
    OpBuilder builder(anchor);
    Location loc = anchor->getLoc();
    Operation *parent = anchor->getParentOp();
    const size_t conjuncts = emitDynamicExtentTiles(builder, loc, g.tiles, dynamicTile, plan, fleet, nextGemmIndex);
    if (report)
      parent->emitRemark() << "GEMM of " << g.where << " with symbolic extents (" << g.summary
                           << ") lowered from its record as tiles of " << dynamicTile << "x" << dynamicTile << "x"
                           << dynamicTile << ", " << regions << " exact region(s) each, under a run-time guard of "
                           << conjuncts << " conjunct(s); the nest itself runs over what the tiles leave, and "
                           << "as written where the guard fails";
    return success();
  }

  /// EXPERIMENTAL, dynamic-strategy=orcjit-hetero (Systolic/DynamicGemmJit.h): the same GEMM,
  /// after the same gates, as one call of the runtime under the same run-time test, which
  /// plans and compiles the GEMM for the run's extents. The plan's options are the pass's; a
  /// plan of one 1 x 1 x 1 tile here checks them and the fleet now, as the default strategy's
  /// plan does, rather than at the first run.
  LogicalResult lowerDynamicExtentsAtRunTime(const DynamicExtentNest &g, const SystolicFleet &fleet,
                                             std::string &why, bool &hardError) {
    Operation *anchor = g.tiles.anchor;
    if (fleet.resources.empty()) {
      why = "dynamic-strategy=orcjit-hetero plans the GEMM at run time over the module's systolic.device "
            "fleet, and the module declares none";
      return failure();
    }
    if (failed(checkDynamicGemmJitCallee(theModule, why)))
      return failure();
    std::optional<SystolicTilePlan> probe;
    size_t probeRegions = 0;
    if (failed(planMatmulTiles(anchor, 1, 1, 1, fleet, sharedReadBytesPerCycle, costModel, operandPath, probe,
                               probeRegions, why, hardError)))
      return failure();
    DynamicGemmJitOptions jit;
    jit.costModel = costModel;
    jit.operandPath = operandPath;
    jit.sharedReadBytesPerCycle = sharedReadBytesPerCycle;
    FailureOr<std::string> text = buildDynamicGemmJitTemplate(g.tiles, g.where, jit, why);
    if (failed(text))
      return failure();
    Operation *parent = anchor->getParentOp();
    OpBuilder builder(anchor);
    const size_t conjuncts = emitDynamicExtentJitCall(builder, anchor->getLoc(), g.tiles, kDynamicGemmJitCallee, *text);
    ++jitCalls;
    if (!jitTemplateOut.empty())
      jitTemplates.push_back(*text);
    if (report)
      parent->emitRemark() << "GEMM of " << g.where << " with symbolic extents (" << g.summary
                           << ") lowered from its record for specialization at run time "
                           << "(dynamic-strategy=orcjit-hetero): one call of " << kDynamicGemmJitCallee
                           << " under a run-time guard of " << conjuncts << " conjunct(s), with a template of "
                           << text->size() << " byte(s); the nest itself runs as written where the guard fails "
                           << "or the call does not run the GEMM";
    return success();
  }

  /// After every nest, where a GEMM was lowered to a call of the runtime: the fleet, which
  /// every template copied, erased where no tile is left to refer to it
  /// (eraseFleetCopiedToTemplates); and, with jit-template-out, every template, in the order of
  /// the GEMMs, one module each.
  LogicalResult finishJitCalls() {
    if (jitCalls != 0) {
      const size_t erased = eraseFleetCopiedToTemplates(theModule);
      if (report && erased)
        theModule.emitRemark() << "the module's " << erased << " systolic.device op(s) erased: no "
                               << "systolic.matmul_tile is left to refer to them, and each template of "
                               << "dynamic-strategy=orcjit-hetero holds its own copy";
    }
    if (jitTemplateOut.empty())
      return success();
    std::error_code error;
    llvm::raw_fd_ostream out(jitTemplateOut, error);
    if (error) {
      theModule.emitError() << "systolic-lower-from-records: jit-template-out: " << jitTemplateOut << ": "
                            << error.message();
      return failure();
    }
    for (size_t t = 0; t < jitTemplates.size(); ++t)
      out << (t ? "\n// -----\n" : "") << jitTemplates[t];
    return success();
  }

  /// Stage 3 for each of `drivenNests`, in order: each lowered from its record, or a remark.
  LogicalResult lowerDrivenNests(const mlir::systolic::NestRecordFile &file,
                                 const mlir::systolic::BoundNests &bound,
                                 ArrayRef<Operation *> drivenNests, const SystolicFleet &fleet,
                                 unsigned indexWidth, bool sayAll) {
    const mlir::systolic::NestRecordFile *records = &file;
    for (Operation *loop : drivenNests) {
      std::string why;
      // The front end's verdict first, where there is a hand-off: it can only refuse.
      FailureOr<mlir::systolic::RecordDrivenGemm> driven = failure();
      const mlir::systolic::BoundNests::Nest *handed = handoff ? bound.find(loop) : nullptr;
      std::string notHanded;
      if (handed && !handoff->accepts(func::FuncOp(handed->function).getSymName(), handed->ordinal,
                                      handed->binding ? StringRef(handed->binding->sha256) : StringRef(),
                                      indexWidth, notHanded))
        why = (llvm::Twine("nest ") + llvm::Twine(handed->ordinal) + " of " +
               func::FuncOp(handed->function).getSymName() + ": " + notHanded)
                  .str();
      else {
        // A record whose extents are symbols has its own reading.
        bool dynamic = false;
        FailureOr<DynamicExtentNest> extents =
            mlir::systolic::analyzeDynamicExtentNest(*records, bound, loop, indexWidth, dynamic, why);
        if (dynamic) {
          bool hardError = false;
          if (succeeded(extents) && failed(lowerDynamicExtents(*extents, fleet, why, hardError))) {
            if (hardError)
              return failure();
            why = extents->where + ": " + why;
            extents = failure();
          }
          if (failed(extents))
            loop->emitRemark() << "GEMM not lowered from its record: " << why;
          continue;
        }
        why.clear();
        driven = mlir::systolic::analyzeRecordDrivenNest(*records, bound, loop, indexWidth, recordTableBudget,
                                                         allowScalarElementwise, why);
      }
      // A refusal is said where the research found a multiply-accumulate in the nest (its
      // record has a GEMM), or always with sayAll (report=true in the records mode); other
      // loops stay as they are, silently.
      auto worthSaying = [&]() {
        if (sayAll)
          return true;
        const mlir::systolic::BoundNests::Nest *nest = bound.find(loop);
        const llvm::json::Object *record =
            nest ? records->nest(func::FuncOp(nest->function).getSymName(), nest->ordinal) : nullptr;
        return record && record->getObject("gemm");
      };
      if (failed(driven)) {
        if (worthSaying())
          loop->emitRemark() << "GEMM not lowered from its record: " << why;
        continue;
      }
      bool hardError = false;
      if (succeeded(lowerRecordDriven(*driven, fleet, why, hardError)))
        continue;
      if (hardError) {
        return failure();
      }
      loop->emitRemark() << "GEMM not lowered from its record: " << driven->where << ": " << why;
    }
    return success();
  }
};

} // namespace

LogicalResult mlir::systolic::runLowerFromRecords(ModuleOp module, StringRef recordsPath,
                                                  const RecordDrivenOptions &options) {
  FailureOr<SystolicFleet> fleet = collectSystolicFleet(module);
  if (failed(fleet))
    return failure();
  std::string error;
  FailureOr<NestRecordFile> records = NestRecordFile::load(recordsPath, error);
  if (failed(records)) {
    module.emitError() << "systolic-lower-from-records: nest-records: " << error;
    return failure();
  }
  std::optional<FrontendHandoff> handoff;
  if (!options.handoffPath.empty()) {
    FailureOr<FrontendHandoff> read = FrontendHandoff::load(options.handoffPath, error);
    if (failed(read)) {
      module.emitError() << "systolic-lower-from-records: handoff: " << error;
      return failure();
    }
    handoff = std::move(*read);
  }
  const unsigned indexWidth =
      DataLayout(module).getTypeSizeInBits(IndexType::get(module.getContext())).getFixedValue();
  // Every outermost loop's binding, before anything is lowered; and every one of them, in
  // program order, taken now, while every anchor is in place.
  const BoundNests bound(module);
  SmallVector<Operation *> nests;
  module.walk([&](func::FuncOp function) {
    for (Operation *loop : outermostLoops(function))
      if (bound.find(loop))
        nests.push_back(loop);
  });
  int64_t nextGemmIndex = nextSystolicGemmIndex(module);
  RecordDriven lowering(module, options, nextGemmIndex);
  lowering.handoff = handoff ? &*handoff : nullptr;
  if (failed(lowering.lowerDrivenNests(*records, bound, nests, *fleet, indexWidth, /*sayAll=*/options.report)))
    return failure();
  return lowering.finishJitCalls();
}
