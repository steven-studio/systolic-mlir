//===- RecordDrivenLowering.h - GEMMs lowered from records alone -*- C++ -*-===//
//
// The lowering of a loop nest's GEMM from its record (stage 3 of
// docs/GENERALIZED_GEMM_SCOPE.md) as a step of its own, and the pass that is nothing but
// that step, --systolic-lower-from-records.
//
// A record is written outside this project, by the recognizer and its checkers (gemm-opt,
// or generalized-gemm-nest-report). Here it is read: checked by itself
// (Systolic/NestRecordChecks.h), compared with the nest's own IR and turned into operand
// views or tables (Systolic/NestRecordLowering.h), gated on aliasing and on the
// floating-point policy, planned on the fleet and emitted (Systolic/MatmulTileLowering.h).
// No recognizer of this project is asked whether the nest is a GEMM: the files behind this
// header do not depend on Systolic/AffineMatmulAnalysis.h or on anything that brings it,
// and test/Systolic/architecture_layering.mlir fails when they come to.
//
// Two callers. The records mode of --affine-matmul-to-systolic
// (GeneralizedMatmulToSystolic.cpp, in the legacy frontend) hands over the nests its own
// recognizer found no GEMM in. runLowerFromRecords hands over every outermost loop.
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
  bool assumeNoAlias = false;
  bool allowFpReassociation = false;
  double sharedReadBytesPerCycle = 0.0;
  std::string costModel, operandPath;
  bool report = false;
};

/// Each of `nests`, in order, lowered from its record in `file`, or left as it is with a
/// remark. A refusal is said where the record has a GEMM, or for every nest with `sayAll`.
/// `nextGemmIndex` is the caller's numbering of the GEMMs lowered through a plan. Fails only
/// on a hard error, which has been reported.
LogicalResult lowerNestsFromRecords(ModuleOp module, const RecordDrivenOptions &options,
                                    const NestRecordFile &file, const BoundNests &bound,
                                    ArrayRef<Operation *> nests, const SystolicFleet &fleet,
                                    unsigned indexWidth, int64_t &nextGemmIndex, bool sayAll);

/// --systolic-lower-from-records: every outermost loop of every function of `module`, as the
/// module stands, lowered from its record in the file `recordsPath`, or left as it is. Fails
/// when the file is no file of records, the fleet is ill-formed, or a lowering fails hard.
LogicalResult runLowerFromRecords(ModuleOp module, StringRef recordsPath,
                                  const RecordDrivenOptions &options);

} // namespace systolic
} // namespace mlir

#endif // SYSTOLIC_RECORDDRIVENLOWERING_H
