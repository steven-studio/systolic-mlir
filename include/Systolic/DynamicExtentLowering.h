//===- DynamicExtentLowering.h - A record whose extents are symbols -*- C++ -*-===//
//
// The record of a GEMM whose loops run to values of the run (for i = 0 to %M), against the
// nest's own IR. gemm-opt verifies such a nest over a scope, a range of each value, and its
// record says under which runtime guard every access is inside its root
// (gemm.dynamic_bounds; NestRecordChecks.h, RecordAtNest::dynamicExtents). What is compared
// here, and refused when it differs:
//
//   the nest       a perfect nest of three loops, scf.for or affine.for, that carry no value,
//                  each from the constant 0 by 1 to a constant or to one SSA value;
//   the levels     level l of the record is the loop at depth l: its axis one of I, J and K,
//                  each once; its upper bound the constant the loop has, or the parameter the
//                  record names, which must be the very SSA value the loop runs to: argument
//                  n of the function, or memref.dim of root r at the constant d. A record
//                  that names another argument or another extent is refused;
//   the scope      every parameter a level runs to is named by the record's scope, the ranges
//                  the checkers verified the nest over. The scope bounds no run: the tiles
//                  are emitted for every value of the extents (see below);
//   the update     the innermost body is one multiply-accumulate in f32 whose flags and
//                  accumulator side are the record's;
//   the views      the body's three accesses are the record's views: C[i][j], A[i][k] and
//                  B[k][j] of the record's roots, each subscript one loop's counter, rows
//                  first. A view of another shape (an offset, a scale, a transposed operand)
//                  is refused: nothing says it could not be lowered, it is not done here;
//   the guard      every conjunct of gemm.dynamic_bounds.runtime_guard is read, and its
//                  right-hand side is one upper bound of a level, taken once: in 64 bits at
//                  every value of the run.
//
// What rests on what. The record's checkers (the ordered fold, Theorem 13) verified the nest
// over its scope, a finite range of each value. The tiles are run at every value of the
// extents that is at least 1 and satisfies the guard, inside the scope or not. Outside it
// they rest on two things only: the record's in-bounds claim, which gemm-opt proves with the
// solver at every value of the index width (no range of the scope is a premise of it), and
// this file's own reading of the nest above, three loops from 0 by 1 around the one update
// C[i][j] += A[i][k] * B[k][j], which is the same at every extent. Nothing here says that the
// checkers verified the nest at those values: they did not.
//
// What is emitted, and under which run-time test, is emitDynamicExtentTiles
// (Systolic/MatmulTileLowering.h). The test repeats the record's guard and adds
// the six comparisons of an extent with a loop's upper bound that the three views need, so
// that a record whose guard was cut short is still run inside its roots.
//
//===----------------------------------------------------------------------===//

#ifndef SYSTOLIC_DYNAMICEXTENTLOWERING_H
#define SYSTOLIC_DYNAMICEXTENTLOWERING_H

#include "Systolic/MatmulTileLowering.h"
#include "Systolic/NestRecordChecks.h"

#include <string>

namespace mlir::systolic {

struct DynamicExtentNest {
  DynamicExtentTiles tiles;
  std::string where;   // "nest N of F"
  std::string summary; // The extents, as the record names them.
  bool reassoc = false;
};

/// The nest at `anchor` from its record, when the record is one whose extents are symbols:
/// `applies` says whether it is (when not, nothing else is set and the caller reads the
/// record as it reads every other). A failure has its reason in `why`.
FailureOr<DynamicExtentNest> analyzeDynamicExtentNest(const NestRecordFile &file, const BoundNests &bound,
                                                      Operation *anchor, unsigned indexWidth, bool &applies,
                                                      std::string &why);

} // namespace mlir::systolic

#endif // SYSTOLIC_DYNAMICEXTENTLOWERING_H
