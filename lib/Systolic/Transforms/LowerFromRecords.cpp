//===- LowerFromRecords.cpp - --systolic-lower-from-records ----------------===//
//
// The pass of the backend that reads verified records and nothing else: every outermost
// loop of the module is lowered to systolic.matmul_tile from its record in nest-records
// (Systolic/RecordDrivenLowering.h), or left as it is with the reason. The records are
// written outside this project, by `gemm-opt` of gemm-opt-mlir, whose `--target=systolic`
// names this pass's input; which nest is a GEMM is theirs to say and to prove, and with
// handoff=FILE that target's verdict is read too (Systolic/FrontendHandoff.h). What stays
// here is what a lowering owes whatever told it so: the record's own checks and its binding
// to the nest in front of it, the nest's own index arithmetic against the record's views,
// the alias gate, the floating-point policy, and the exact partition of the plan's tiles.
//
// This project has no recognizer of its own: the one it had (the legacy frontend) is gone,
// and test/Systolic/architecture_layering.mlir fails when a file comes to name it again.
//
//===----------------------------------------------------------------------===//

#include "Systolic/NestRecordLowering.h"
#include "Systolic/Passes.h"
#include "Systolic/RecordDrivenLowering.h"
#include "Systolic/SystolicDialect.h"

#include "mlir/Dialect/Affine/IR/AffineOps.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/Bufferization/IR/Bufferization.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/Dialect/Tensor/IR/Tensor.h"
#include "mlir/Pass/Pass.h"

using namespace mlir;
using namespace mlir::systolic;

namespace {

struct LowerFromRecordsPass : public PassWrapper<LowerFromRecordsPass, OperationPass<ModuleOp>> {
  MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(LowerFromRecordsPass)

  LowerFromRecordsPass() = default;
  LowerFromRecordsPass(const LowerFromRecordsPass &other) : PassWrapper(other) {}

  StringRef getArgument() const final { return "systolic-lower-from-records"; }
  StringRef getDescription() const final {
    return "Lower each loop nest that has a verified record of a GEMM (nest-records) over the "
           "systolic.device fleet to scheduled systolic.matmul_tile regions, from the record "
           "alone: no recognizer of this project is run";
  }

  Option<std::string> nestRecords{
      *this, "nest-records",
      llvm::cl::desc("The file of records of the module's loop nests (format "
                     "generalized-gemm-nest/2), as gemm-opt writes it. Required. A nest is "
                     "lowered only where its record is about this nest of this input (its "
                     "binding), complete and verified, and the nest's own checks pass"),
      llvm::cl::init("")};
  Option<std::string> handoff{
      *this, "handoff",
      llvm::cl::desc("The front end's hand-off of the module's loop nests, as `gemm-opt "
                     "--target=systolic` writes it. With it, a nest is lowered only where that "
                     "target accepted the nest's contract, for this nest's binding and at this "
                     "module's index width; every other nest is left with its reason. It can "
                     "only refuse: an accepted nest is still checked here"),
      llvm::cl::init("")};
  Option<int64_t> recordTableBudget{
      *this, "record-table-budget",
      llvm::cl::desc("The most iterations a nest's domain may have for the tables of its "
                     "addresses to be built at compile time"),
      llvm::cl::init(mlir::systolic::kDefaultRecordTableBudget)};
  Option<bool> scalarElementwise{
      *this, "scalar-elementwise",
      llvm::cl::desc("Lower an element-wise nest too: where every loop of a nest is a batch loop of "
                     "its record and I, J and K have one value each, every iteration is one "
                     "multiply-accumulate, lowered as a GEMM of 1 x 1 x 1 run once per iteration, in "
                     "the nest's order. Off by default: such a nest has no reduction for an array "
                     "to run, and each iteration costs an invocation; it is then left as it is"),
      llvm::cl::init(false)};
  Option<int64_t> dynamicTile{
      *this, "dynamic-tile",
      llvm::cl::desc("The side of the tiles of a GEMM whose extents are values of the run (a record "
                     "with gemm.dynamic_bounds): the tiles are of this size in I, J and K, run under "
                     "a run-time test of the record's guard, at every value of the extents, and the nest itself runs over "
                     "what they leave and where the test fails"),
      llvm::cl::init(4)};
  Option<std::string> dynamicStrategy{
      *this, "dynamic-strategy",
      llvm::cl::desc("How a GEMM whose extents are values of the run is lowered: tiles (default), "
                     "the tiles of dynamic-tile above; or orcjit-hetero (EXPERIMENTAL, "
                     "Systolic/DynamicGemmJit.h), one call of the runtime systolic_orcjit_hetero_gemm "
                     "under the same run-time test, which specializes the GEMM to the run's M, N and K, "
                     "plans it over the fleet and compiles it at run time (link the program with the "
                     "library systolic_orcjit); the nest itself runs where the test fails"),
      llvm::cl::init("tiles")};
  Option<std::string> jitTemplateOut{
      *this, "jit-template-out",
      llvm::cl::desc("With dynamic-strategy=orcjit-hetero: also write the template of each such GEMM, "
                     "the module the runtime specializes, to this file (modules separated by "
                     "`// -----`), for tests and inspection"),
      llvm::cl::init("")};
  Option<bool> assumeNoAlias{
      *this, "assume-no-alias",
      llvm::cl::desc("Assume that A and B never overlap C. Without it, the operands must be "
                     "provably disjoint: distinct allocations, or llvm.noalias (C restrict) "
                     "arguments"),
      llvm::cl::init(false)};
  Option<bool> allowFpReassociation{
      *this, "allow-fp-reassociation",
      llvm::cl::desc("Permit reassociating the floating-point accumulation. Without it only "
                     "nests whose accumulation carries the `reassoc` fast-math flag are lowered"),
      llvm::cl::init(false)};
  Option<double> sharedReadBytesPerCycle{
      *this, "shared-read-bytes-per-cycle",
      llvm::cl::desc("Operand-read bandwidth all accelerators share, bytes per cycle (0: every "
                     "accelerator fills independently)"),
      llvm::cl::init(0.0)};
  Option<std::string> costModel{*this, "cost-model",
                                llvm::cl::desc("Cost model of the search: v2 (default) or v1"),
                                llvm::cl::init("v2")};
  Option<std::string> operandPath{
      *this, "operand-path",
      llvm::cl::desc("Cost model v2: the bitstream's operand path, v1 (default) or v2"),
      llvm::cl::init("v1")};
  Option<bool> report{*this, "report",
                      llvm::cl::desc("Emit a remark per lowered GEMM with its partition and predicted "
                                     "makespan, and per nest that is left with the reason"),
                      llvm::cl::init(false)};

  void getDependentDialects(DialectRegistry &registry) const override {
    registry.insert<affine::AffineDialect, arith::ArithDialect, bufferization::BufferizationDialect,
                    scf::SCFDialect, tensor::TensorDialect, memref::MemRefDialect, SystolicDialect>();
  }

  void runOnOperation() override {
    if (nestRecords.empty()) {
      getOperation().emitError() << "systolic-lower-from-records: nest-records names the file of "
                                    "records, and none is given";
      signalPassFailure();
      return;
    }
    RecordDrivenOptions options;
    options.recordTableBudget = recordTableBudget;
    options.allowScalarElementwise = scalarElementwise;
    if (dynamicTile < 1) {
      getOperation().emitError() << "systolic-lower-from-records: dynamic-tile is the side of a tile, at least 1";
      signalPassFailure();
      return;
    }
    options.dynamicTile = dynamicTile;
    const std::string &strategy = dynamicStrategy.getValue();
    if (strategy != kDynamicStrategyTiles && strategy != kDynamicStrategyOrcJitHetero) {
      getOperation().emitError() << "systolic-lower-from-records: dynamic-strategy is " << kDynamicStrategyTiles
                                 << " (the default) or " << kDynamicStrategyOrcJitHetero << ", not '"
                                 << strategy << "'";
      signalPassFailure();
      return;
    }
    options.dynamicStrategy = dynamicStrategy.getValue();
    options.jitTemplateOut = jitTemplateOut.getValue();
    options.handoffPath = handoff.getValue();
    options.assumeNoAlias = assumeNoAlias;
    options.allowFpReassociation = allowFpReassociation;
    options.sharedReadBytesPerCycle = sharedReadBytesPerCycle;
    options.costModel = costModel.getValue();
    options.operandPath = operandPath.getValue();
    options.report = report;
    if (failed(runLowerFromRecords(getOperation(), nestRecords.getValue(), options)))
      signalPassFailure();
  }
};

} // namespace

std::unique_ptr<Pass> mlir::systolic::createLowerFromRecordsPass() {
  return std::make_unique<LowerFromRecordsPass>();
}

void mlir::systolic::registerLowerFromRecordsPass() { PassRegistration<LowerFromRecordsPass>(); }
