//===- NestRecordGate.h - Records of loop nests as a gate -------*- C++ -*-===//
//
// Stage 2 of docs/GENERALIZED_GEMM_SCOPE.md. With the option `nest-records=FILE`,
// --affine-matmul-to-systolic lowers a GEMM only where FILE, written by the research
// recognizer (research/generalized-gemm, generalized-gemm-nest-report), has a record of
// the GEMM's loop nest that
//
//   - is about this nest of this input: the binding the record carries
//     (Systolic/NestBinding.h) is the one computed here of the nest as it stands at the
//     pass's input, the function's roots are the ones the record names, and the record's
//     claims are made at this program's index width;
//   - is complete and verified: every field read below is there and well formed, the
//     status is VERIFIED, the ordered fold is verified over the whole scope at the
//     symbolic tier, nothing is refused, no range of any argument restricts the claims,
//     and no record claims to authorize a lowering;
//   - agrees with what the production recognizer found, field by field: M, N and K; the
//     loop of I, J and K with its bounds; each operand's root and, per dimension, the loop
//     it reads, the scale and the constant; the element type; the update (the operations,
//     the order of the addition's operands, the flags of both operations); and the
//     separations the record assumed, which must be the pairs the lowering's alias gate
//     checks itself.
//
// A record is a gate and nothing more. It never replaces a check of the lowering: the
// lowering then runs as it does without records, with its alias gate, its
// floating-point policy, its bounds and its exact partition. Without the option nothing
// here is called. Anything missing, stale, malformed or different leaves the nest as it
// is, with a remark that says which.
//
// Stage 3 (Systolic/NestRecordLowering.h) reads the same records for nests the production
// recognizer finds no GEMM in: checkRecordAtNest is the checks of a record by itself, shared
// by both; what stage 2 then compares with the recognizer, stage 3 compares with the nest.
//
//===----------------------------------------------------------------------===//
#ifndef SYSTOLIC_NESTRECORDGATE_H
#define SYSTOLIC_NESTRECORDGATE_H

#include "Systolic/AffineMatmulAnalysis.h"
#include "Systolic/NestRecordChecks.h"

#include <string>

namespace mlir::systolic {

struct NestRecordDecision {
  bool agrees = false;
  std::string why;     // When the record does not let the lowering go ahead.
  std::string summary; // When it does: what was compared.
};

/// Whether the record of `matmul`'s nest lets the dense lowering of `matmul` go ahead.
/// `indexWidth` is the program's index width.
NestRecordDecision checkNestRecord(const NestRecordFile &file, const BoundNests &bound,
                                   const LogicalMatmul &matmul, unsigned indexWidth);

} // namespace mlir::systolic

#endif // SYSTOLIC_NESTRECORDGATE_H
