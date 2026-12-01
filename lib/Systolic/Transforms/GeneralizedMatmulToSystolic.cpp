//===- GeneralizedMatmulToSystolic.cpp - GEMMs lowered with records --------===//
//
// The records mode of --affine-matmul-to-systolic: see Systolic/GeneralizedMatmulToSystolic.h.
// Here is the mode's walk: which nest goes which way, and what is said of a nest that is
// left. The lowering of a GEMM from its record (its gates, its plan, and what is emitted in
// which order, by the record's formulas or by its tables) is RecordDrivenLowering.cpp's,
// which this project's recognizer is no part of; how each step is emitted is
// MatmulTileLowering.cpp's. This file makes no operation of the affine, arith or memref
// dialects and looks up no symbol. That boundary is a test:
// test/Systolic/architecture_layering.mlir fails when the header of the memref or arith
// operations, or of the partition into boxes, becomes a dependency of this file, through an
// #include here or in a header included here. The record's own checks are
// NestRecordGate.cpp's, the nest's own checks and the formulas and tables are
// NestRecordLowering.cpp's, and the dense lowering of a GEMM the affine recognizer finds is
// the pass's (AffineMatmulToSystolic.cpp, lowerOne), called through DenseMatmulLowering.
//
//===----------------------------------------------------------------------===//

#include "Systolic/GeneralizedMatmulToSystolic.h"

#include "Systolic/NestRecordGate.h"
#include "Systolic/RecordDrivenLowering.h"

#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Interfaces/DataLayoutInterfaces.h"

#include <string>

using namespace mlir;
using namespace mlir::systolic;

namespace {

/// One run of the records mode. The options are members under the names the pass gives
/// them, so what was the pass's code reads here as it did there.
struct RecordsMode : GeneralizedMatmulOptions {
  RecordsMode(ModuleOp module, const GeneralizedMatmulOptions &options,
              int64_t &nextGemmIndex, DenseMatmulLowering lowerOne)
      : GeneralizedMatmulOptions(options), theModule(module),
        nextGemmIndex(nextGemmIndex), lowerOne(lowerOne) {}

  ModuleOp theModule;
  /// The systolic.gemm index the next GEMM lowered through a plan gets: the pass's.
  int64_t &nextGemmIndex;
  /// The dense lowering of a GEMM the affine recognizer found: the pass's.
  DenseMatmulLowering lowerOne;

  ModuleOp getOperation() const { return theModule; }

  /// Stage 2 of docs/GENERALIZED_GEMM_SCOPE.md: the dense path, gated by the records of
  /// nest-records (Systolic/NestRecordGate.h). A record is about a nest as the input has
  /// it, so nothing rewrites a nest before its gate: the steps that do (last-write-wins,
  /// the untiling of written tilings, the normalization of parallelotope domains, the
  /// hoisting of repetition loops) are not run, and neither are the paths that read no
  /// records. Each GEMM that passes its gate is lowered by lowerOne, with every check it
  /// makes without records, where it stands and in program order.
  LogicalResult run() {
    ModuleOp module = getOperation();
    if (generalAffine || kernelCosetOffload || certifiedOffloadFirst || commonFiberOffload || fpDistribute) {
      module.emitError() << "affine-matmul-to-systolic: nest-records is read on the dense path "
                            "only; general-affine, kernel-coset-offload, certified-offload-first, "
                            "common-fiber-offload and fp-distribute take other paths, which read "
                            "no records";
      return failure();
    }
    FailureOr<SystolicFleet> fleet = collectSystolicFleet(module);
    if (failed(fleet)) {
      return failure();
    }
    std::string error;
    FailureOr<mlir::systolic::NestRecordFile> records =
        mlir::systolic::NestRecordFile::load(nestRecords, error);
    if (failed(records)) {
      module.emitError() << "affine-matmul-to-systolic: nest-records: " << error;
      return failure();
    }
    const unsigned indexWidth =
        DataLayout(module).getTypeSizeInBits(IndexType::get(module.getContext())).getFixedValue();
    // Every outermost loop's binding, before anything is lowered.
    const mlir::systolic::BoundNests bound(module);
    nextGemmIndex = nextSystolicGemmIndex(module);

    SmallVector<AffineMatmulCandidate> candidates;
    collectAffineMatmulCandidates(module.getOperation(), candidates);
    SmallVector<LogicalMatmul, 1> matmuls;
    for (AffineMatmulCandidate candidate : candidates) {
      AffineMatmulRecognitionOptions recognition;
      recognition.countersAsWritten = true;
      recognition.reductionBatches = reductionBatches;
      std::string notRecognized;
      GemmMappingClass notRecognizedClass = GemmMappingClass::ProvenInvalid;
      auto result = recognizeLogicalMatmul(candidate, &notRecognized,
                                           &notRecognizedClass, recognition);
      if (failed(result))
        continue;
      if (llvm::any_of(matmuls, [&](const LogicalMatmul &m) {
            return m.outputStore == result->outputStore;
          }))
        continue;
      matmuls.push_back(*result);
    }
    // Stage 3: the outermost loops in which the recognizer found no GEMM, in program order,
    // taken now, while every anchor is in place.
    SmallVector<Operation *> drivenNests;
    if (recordDriven)
      module.walk([&](func::FuncOp function) {
        for (Operation *loop : mlir::systolic::outermostLoops(function))
          if (bound.find(loop) && llvm::none_of(matmuls, [&](const LogicalMatmul &m) {
                return m.anchor == loop || loop->isAncestor(m.anchor);
              }))
            drivenNests.push_back(loop);
      });
    for (const LogicalMatmul &matmul : matmuls) {
      mlir::systolic::NestRecordDecision decision =
          mlir::systolic::checkNestRecord(*records, bound, matmul, indexWidth);
      if (!decision.agrees) {
        auto remark = matmul.anchor->emitRemark()
                      << "affine GEMM not lowered to systolic.matmul_tile: nest record: "
                      << decision.why;
        if (classify)
          remark << " [" << stringifyGemmMappingClass(GemmMappingClass::Unknown) << "]";
        continue;
      }
      if (report)
        matmul.anchor->emitRemark() << "nest record agrees: " << decision.summary;
      std::string why;
      GemmMappingClass mappingClass = GemmMappingClass::ProvenValid;
      bool hardError = false;
      if (succeeded(lowerOne(matmul, *fleet, why, mappingClass, hardError)))
        continue;
      if (hardError) {
        return failure();
      }
      auto remark = matmul.anchor->emitRemark()
                    << "affine GEMM not lowered to systolic.matmul_tile: " << why;
      if (classify)
        remark << " [" << stringifyGemmMappingClass(mappingClass) << "]";
    }
    return lowerDrivenNests(*records, bound, drivenNests, *fleet, indexWidth, /*sayAll=*/report);
  }

  /// Stage 3 for each of `drivenNests`, in order: Systolic/RecordDrivenLowering.h.
  LogicalResult lowerDrivenNests(const mlir::systolic::NestRecordFile &file,
                                 const mlir::systolic::BoundNests &bound,
                                 ArrayRef<Operation *> drivenNests, const SystolicFleet &fleet,
                                 unsigned indexWidth, bool sayAll) {
    RecordDrivenOptions options;
    options.recordTableBudget = recordTableBudget;
    options.assumeNoAlias = assumeNoAlias;
    options.allowFpReassociation = allowFpReassociation;
    options.sharedReadBytesPerCycle = sharedReadBytesPerCycle;
    options.costModel = costModel;
    options.operandPath = operandPath;
    options.report = report;
    return lowerNestsFromRecords(getOperation(), options, file, bound, drivenNests, fleet, indexWidth,
                                 nextGemmIndex, sayAll);
  }

  /// generalized-fallback: after the pass's own paths have run on the module. The nests left
  /// that are still as they were at the pass's input (`atInput`) and in which the dense
  /// recognizer finds no GEMM are lowered from their records (stage 3), each where it stands.
  /// A nest the recognizer finds a GEMM in stays as the pass's paths left it: they refused it
  /// for a reason of their own, and a record never overrules a refusal.
  LogicalResult runFallback(const mlir::systolic::BoundNests &atInput) {
    ModuleOp module = getOperation();
    FailureOr<SystolicFleet> fleet = collectSystolicFleet(module);
    if (failed(fleet))
      return failure();
    std::string error;
    FailureOr<mlir::systolic::NestRecordFile> records =
        mlir::systolic::NestRecordFile::load(nestRecords, error);
    if (failed(records)) {
      module.emitError() << "affine-matmul-to-systolic: nest-records: " << error;
      return failure();
    }
    const unsigned indexWidth =
        DataLayout(module).getTypeSizeInBits(IndexType::get(module.getContext())).getFixedValue();
    const mlir::systolic::BoundNests bound(module, atInput);
    nextGemmIndex = nextSystolicGemmIndex(module);

    SmallVector<AffineMatmulCandidate> candidates;
    collectAffineMatmulCandidates(module.getOperation(), candidates);
    SmallVector<Operation *> recognized;
    for (AffineMatmulCandidate candidate : candidates) {
      AffineMatmulRecognitionOptions recognition;
      recognition.countersAsWritten = true;
      recognition.reductionBatches = reductionBatches;
      std::string notRecognized;
      GemmMappingClass notRecognizedClass = GemmMappingClass::ProvenInvalid;
      auto result = recognizeLogicalMatmul(candidate, &notRecognized, &notRecognizedClass, recognition);
      if (succeeded(result))
        recognized.push_back(result->anchor);
    }
    SmallVector<Operation *> drivenNests;
    module.walk([&](func::FuncOp function) {
      for (Operation *loop : mlir::systolic::outermostLoops(function))
        if (bound.find(loop) && llvm::none_of(recognized, [&](Operation *anchor) {
              return anchor == loop || loop->isAncestor(anchor);
            }))
          drivenNests.push_back(loop);
    });
    return lowerDrivenNests(*records, bound, drivenNests, *fleet, indexWidth, /*sayAll=*/false);
  }
};

} // namespace

LogicalResult mlir::systolic::runGeneralizedMatmulToSystolic(
    ModuleOp module, const GeneralizedMatmulOptions &options,
    int64_t &nextGemmIndex, DenseMatmulLowering lowerOne) {
  return RecordsMode(module, options, nextGemmIndex, lowerOne).run();
}

LogicalResult mlir::systolic::runGeneralizedMatmulFallback(ModuleOp module,
                                                           const GeneralizedMatmulOptions &options,
                                                           int64_t &nextGemmIndex,
                                                           const BoundNests &atInput) {
  auto noDenseLowering = [](const LogicalMatmul &, const SystolicFleet &, std::string &why,
                            GemmMappingClass &, bool &) -> LogicalResult {
    why = "the fallback lowers no GEMM of the dense recognizer";
    return failure();
  };
  return RecordsMode(module, options, nextGemmIndex, noDenseLowering).runFallback(atInput);
}

