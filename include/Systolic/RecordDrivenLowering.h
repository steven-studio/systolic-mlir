//===- RecordDrivenLowering.h - GEMMs lowered from records alone -*- C++ -*-===//
//
// The lowering of a loop nest's GEMM from its record (stage 3 of
// docs/GENERALIZED_GEMM_SCOPE.md) as a step of its own, and the pass that is nothing but
// that step, --systolic-lower-from-records.
//
// A record is written outside this project, by the recognizer and its checkers (gemm-opt,
// of gemm-opt-mlir). Here it is read: checked by itself (Systolic/NestRecordChecks.h),
// compared with the nest's own IR and turned into operand views or tables
// (Systolic/NestRecordLowering.h), gated on aliasing and on the floating-point policy,
// planned on the fleet and emitted (Systolic/MatmulTileLowering.h). This project has no
// recognizer to ask whether the nest is a GEMM: which nest is one is the record's to say and
// to prove, and test/Systolic/architecture_layering.mlir fails when a recognizer comes back.
//
// With handoff=FILE the front end's own verdict is read first (Systolic/FrontendHandoff.h):
// a nest its systolic target did not accept is left as it is, with its reason. That can only
// refuse; what it lets through is checked here as without it.
//
//===----------------------------------------------------------------------===//

#ifndef SYSTOLIC_RECORDDRIVENLOWERING_H
#define SYSTOLIC_RECORDDRIVENLOWERING_H

#include "Systolic/NestRecordChecks.h"
#include "Systolic/SystolicTilePlan.h"

#include "mlir/IR/BuiltinOps.h"
#include "mlir/Support/LLVM.h"

#include <cstdint>
#include <string>

namespace mlir {
namespace systolic {

/// The values of dynamic-strategy (RecordDrivenOptions::dynamicStrategy).
constexpr const char *kDynamicStrategyTiles = "tiles";
constexpr const char *kDynamicStrategyOrcJitHetero = "orcjit-hetero";

/// What the lowering from a record reads of a pass's options.
struct RecordDrivenOptions {
  /// The most iterations a nest's domain may have for tables of its addresses.
  int64_t recordTableBudget = 0;
  /// Lower an element-wise nest too (Systolic/NestRecordLowering.h, "every loop a batch
  /// loop"): a record whose levels are batch levels only and whose I, J and K have one value
  /// each is one multiply-accumulate per iteration of the nest's loops, a GEMM of 1 x 1 x 1 run
  /// once for each. The lowering is sound either way; this is a policy. Such a nest has no
  /// reduction for an array to run and costs one invocation per iteration, so it is left on
  /// the host unless this is set.
  bool allowScalarElementwise = false;
  /// The side of the tiles of a GEMM whose extents are values of the run
  /// (Systolic/DynamicExtentLowering.h): tiles of dynamicTile x dynamicTile x dynamicTile,
  /// and the nest itself over what they leave.
  int64_t dynamicTile = 4;
  /// How such a GEMM is lowered: kDynamicStrategyTiles (the default), the tiles above; or,
  /// EXPERIMENTAL, kDynamicStrategyOrcJitHetero (Systolic/DynamicGemmJit.h), one call of the
  /// runtime that specializes the GEMM to the run's extents and plans it at run time.
  std::string dynamicStrategy = "tiles";
  /// With kDynamicStrategyOrcJitHetero: a file to write each GEMM's template to, or empty.
  std::string jitTemplateOut;
  /// The front end's hand-off (Systolic/FrontendHandoff.h), or empty: with it, only a nest it
  /// accepts is lowered.
  std::string handoffPath;
  bool assumeNoAlias = false;
  bool allowFpReassociation = false;
  double sharedReadBytesPerCycle = 0.0;
  std::string costModel, operandPath;
  bool report = false;
};

/// --systolic-lower-from-records: every outermost loop of every function of `module`, as the
/// module stands, lowered from its record in the file `recordsPath`, or left as it is with a
/// remark: where the record has a GEMM, or for every nest with options.report. Fails when
/// the file is no file of records, the hand-off (options.handoffPath) is none, the fleet is
/// ill-formed, or a lowering fails hard; each has been reported.
LogicalResult runLowerFromRecords(ModuleOp module, StringRef recordsPath,
                                  const RecordDrivenOptions &options);

} // namespace systolic
} // namespace mlir

#endif // SYSTOLIC_RECORDDRIVENLOWERING_H
