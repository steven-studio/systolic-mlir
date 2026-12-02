//===- NestRecordLowering.h - A GEMM lowered from its record ------*- C++ -*-===//
//
// Stage 3 of docs/GENERALIZED_GEMM_SCOPE.md. With
// --affine-matmul-to-systolic="nest-records=FILE record-driven=true", a loop nest in which the
// production recognizer finds no GEMM is lowered from its record: the research recognizer's
// verified coordinates I, J, K and its operand mappings drive the lowering, and the
// production recognizer's success is not asked for. Everything stage 2 checks of the record
// by itself still holds (NestRecordGate.h, checkRecordAtNest): the binding, the roots, the
// index width, the verified claims. What stage 2 then compared with the production recognizer
// is compared here with the nest itself, read from its IR:
//
//   - the nest is a perfect band of loops with constant bounds and step 1, one per level of
//     the record, in its order, with the record's bounds, or with bounds that are the
//     record's less one constant (the record's level is then the counter plus that constant,
//     taken only with closed forms, which are rewritten to the counter before they are
//     compared with the nest's); the record's axes put I, J and K on
//     three of them, and its extents are their trip counts. A loop of the band is an
//     affine.for, an scf.for (bounds and step arith.constant values, an unsigned comparison
//     only of bounds that are not negative), or a counting scf.while: its one carried value is
//     its counter, an index started at a constant; its before region holds one comparison,
//     counter < constant, and hands the counter on as it is; its after region yields
//     counter + 1; its result has no use. An scf.for or scf.while may besides carry index
//     recurrences: a value of index type started at an arith.constant, handed on as itself
//     plus or minus a constant, and not used after the loop. Such a value is read, from the IR
//     alone, as start + step * (counter - lower) of its loop; the record's view must then be
//     that form, as for any index, and a record that says otherwise is refused. A loop that
//     carries anything else (a reduction held in a value, an index started or stepped by a
//     value known at run time, one read after the loop), every carried value of an affine.for,
//     and any other loop are refused;
//   - the innermost body is one multiply-accumulate and pure index arithmetic: three loads,
//     one arith.mulf of two of them, one arith.addf of the product and the third, one store of
//     the sum to the cell the third load read; the record's element type, operations, flags
//     and accumulator side are the nest's; f32 only (the device is binary32);
//   - the operands' memrefs are roots of the function, the ones the record names, with static
//     shapes and the identity layout; the separations the record rests on are proofs by an
//     allocation or the pairs (A, C) and (B, C), which the lowering's alias gate decides.
//
// Then one of two ways to read the operands:
//
//   formulas  The record has closed forms of the views (F(I, K), G(K, J), H(I, J)), proved
//             and affine. Each index the nest computes is read as an affine form of its loop
//             counters (constants, the counters, the index recurrences, addi, subi, muli by a
//             constant, affine.apply of such) and must be the record's form, dimension by dimension, reading only the
//             operand's two roles. The operands are then views of their memrefs: a subview
//             (transposed when the roles are stored the other way) when each of two dimensions
//             reads one role, an explicit view (one reinterpret_cast, positive element strides)
//             otherwise, as for a flat array. Every index is inside the memref, and C's view is
//             one to one (checked exactly over the box).
//   tables    The record is VERIFIED but for the closed forms of some views (the research
//             proposed none, or one that is not affine, as (5 i) mod 16), and the domain is
//             at most `tableBudget` iterations. Every
//             iteration of the nest's static domain is visited at compile time and the
//             addresses of its four accesses evaluated by the nest's own index arithmetic, with
//             no load, no store and no multiply-accumulate (an address that depends on memory,
//             on an argument, or on an operation the evaluator does not know is refused). The
//             tables keep each operand's element offset per (row, column) of its matrix, and
//             hold only if A's address is one per (I, K) whatever J, B's one per (K, J), C's
//             one per (I, J) and the same for the load and the store of the update; every
//             address is inside its memref, and no two cells (I, J) share an address of C.
//             The forward map takes an iteration to (I, J, K) (the counters, from their lower
//             bounds); its reverse holds one iteration per point, so it is a bijection, and
//             each contribution is counted once. A table is built at compile time for the one
//             static domain of the nest, which is every run's: nothing is sampled, and nothing
//             is said of another domain. Tables built at run time are not made.
//
// A second reading. Where the first reading of a record finds the nest outside what it takes
// in one of two ways, the record is read once more as a batched GEMM (NestRecordChecks.h,
// RecordReading::Batches; the gate judges the record again for that reading), and what is
// checked of a batched GEMM is checked of the nest:
//
//   every loop a batch loop   A pointwise record (P the nest's loops, I, J and K without a
//             level) whose A and B do not share one loop, so that the product scatter-add does
//             not take it: C[i + j - 2k][i + 2j + k] += A[...][i + j + k] * B[i + j + k][...].
//             The loops stay where they are, three at most, and each of their iterations is
//             one multiply-accumulate, a GEMM with M = N = K = 1 whose operands are the
//             elements the record's closed forms name. The iterations run in the nest's order.
//             Only with RecordDrivenOptions::allowScalarElementwise (the pass's
//             scalar-elementwise, off by default): the nest has no reduction for an array to
//             run, and every iteration costs an invocation. Without it the nest is left as it
//             is, and the remark says so.
//   ordered output batches    A box whose only refusal is that two logical outputs may share a
//             cell of C, on a nest whose loops the scatter-add does not read (a tiling:
//             for ii = 0; ii < 7; ii += 4, then for i = ii; i < min(ii + 4, 7)). The record's
//             outermost level is read as a batch level: its loop is kept, and each of its
//             iterations is a GEMM over the two other coordinates, in the nest's order, so
//             every cell gets its contributions as the nest gave them. C's view must be one to
//             one within each iteration, checked as for any batch. A tile loop directly around
//             its window (a loop whose bounds read that tile loop's counter, which nothing else
//             reads) is read as the one loop the two are together only when the windows,
//             evaluated at every tile, are each nonempty and each begin where the one before
//             ends: they then cover one range, in increasing order, each value once. A window
//             that overlaps the one before, leaves a value out or is empty is refused.
//
// Nothing here changes the IR; GeneralizedMatmulToSystolic.cpp emits the GEMM from the result,
// after its own alias gate and floating-point policy.
//
//===----------------------------------------------------------------------===//
#ifndef SYSTOLIC_NESTRECORDLOWERING_H
#define SYSTOLIC_NESTRECORDLOWERING_H

#include "Systolic/NestRecordChecks.h"

#include "mlir/IR/Operation.h"
#include "mlir/IR/Value.h"
#include "llvm/ADT/SmallVector.h"

#include <array>
#include <cstdint>
#include <string>

namespace mlir::systolic {

/// How the GEMM reads one memref dimension of an operand, by formulas: the index is
/// scale * y + offset, y the coordinate of the operand's role `role` (0 or 1 in the operand's
/// GEMM order: A (I, K), B (K, J), C (I, J)), counted from 0.
struct DrivenDimension {
  int role = -1;
  int64_t scale = 0;
  int64_t offset = 0;
};

/// One operand of a GEMM lowered from its record.
struct DrivenOperand {
  Value memref;
  /// Formulas, a view of one role per dimension of a rank-2 memref: one entry per dimension.
  llvm::SmallVector<DrivenDimension, 2> dimensions;
  /// Formulas, any other affine view (a flat array, a dimension combining both roles): the
  /// element address of the matrix's (row, column) is elementOffset + elementStrides[0] * row +
  /// elementStrides[1] * column, over the memref's row-major strides; both strides positive.
  bool explicitView = false;
  int64_t elementOffset = 0;
  std::array<int64_t, 2> elementStrides{1, 1};
  /// Tables: the element offset (row-major over the memref's static shape) of each element of
  /// the operand's rows x columns matrix, row by row.
  llvm::SmallVector<int64_t> table;
  /// Experimental (exp/semgus-indirect-dp), formulas with a gather: A[dp[i], k]. When
  /// nonempty, one entry per dimension of `memref`, and the operand is packed before the
  /// tiles: matrix[r][c] = memref[index_0(r, c), ...] (DrivenGather); `dimensions` is then
  /// the identity view of that matrix.
  struct DrivenGather {
    bool gathered = false;   // the index is table[base + coefficient . (r, c)]
    Value table;             // gathered: the one-dimensional integer memref
    bool zeroExtend = false; // gathered: index_castui, not index_cast
    std::array<int64_t, 2> coefficient{0, 0};
    int64_t base = 0;
    /// Track A (exp/general-scatter): plus modScale * ((modCoefficient . (r, c) + modBase)
    /// mod modulus) when modulus > 0: a row read through a closed-form inverse.
    int64_t modScale = 0, modulus = 0, modBase = 0;
    std::array<int64_t, 2> modCoefficient{0, 0};
  };
  llvm::SmallVector<DrivenGather, 2> pack;
  /// A batched GEMM, with an explicit view: per batch loop, what one step of its counter adds
  /// to the element offset.
  llvm::SmallVector<int64_t, 2> elementBatchCoefficients;
  /// A batched GEMM, with a view by `dimensions`: per dimension of `memref`, per batch loop,
  /// what one step of its counter adds to the dimension's index. A dimension of role -1 holds
  /// no role: it is read at `offset` plus these terms.
  llvm::SmallVector<llvm::SmallVector<int64_t, 2>, 3> batchCoefficients;
};

struct RecordDrivenGemm {
  /// A batched GEMM (the record's axis P): the nest's outermost loops, which the lowering
  /// emits again around the tiles, in their order and with their bounds, so that each of
  /// their iterations runs the GEMM on its own slice of every operand
  /// (DrivenOperand::elementBatchCoefficients). Empty: no batch.
  struct BatchLoop {
    int64_t lower = 0, upper = 0, step = 1;
  };
  llvm::SmallVector<BatchLoop, 2> batchLoops;
  int64_t batchTrips = 1; // the iterations of the batch loops together
  bool repeated = false;  // batchLoops holds loops that repeat the GEMM (no operand reads them)
  Operation *anchor = nullptr; // the nest's outermost loop
  int64_t M = 0, N = 0, K = 0;
  bool tables = false;
  std::array<DrivenOperand, 3> operands; // A, B, C
  bool reassoc = false;                  // the accumulation's arith.addf carries reassoc
  /// Experimental: the memrefs gathered from (dp), which the lowering's alias gate checks
  /// against C as it checks A and B: the record assumes them apart from C.
  llvm::SmallVector<Value, 1> gatherTables;
  /// Experimental (exp/general-scatter), a C that is no view of its memref:
  ///   inverse  Track A. C's row is (a i + b) mod M, a bijection of I's range onto [0, M);
  ///            A (and B) are packed, A's rows read at the closed-form inverse
  ///            ((a^-1 m + c) mod M), and C is written as a view (operands[2].dimensions).
  ///   scatter  Track B. C's address is any function of (i, j) the nest computes, through
  ///            read-only tables at any depth, with collisions. A and B are packed; the tiles
  ///            write a zeroed M x N matrix T; at run time every target is computed and
  ///            checked inside C (and every table index inside its table) before anything
  ///            is written, and the cells of T are added into C through a two-layer inverse
  ///            map (bucket offsets per cell of C, sources sorted by cell), each cell of C
  ///            written once. When a check fails the nest runs as written instead.
  bool inverse = false;
  bool scatter = false;
  struct ScatterSource {
    Operation *store = nullptr;          // C's store: its indices are recomputed
    llvm::SmallVector<Operation *> slice; // the nest's operations computing them, in order
    Value counterI, counterJ;            // the band's counters of I and J
    int64_t lowerI = 0, lowerJ = 0;      // their lower bounds
    /// exp/k-scatter: C's address reads K too (a pointwise record). The tiles then compute
    /// every product A[i][k] * B[k][j] once, a K = 1 GEMM per k into products[k], and the
    /// two-layer inverse map buckets the (k, i, j) products by cell of C.
    bool products = false;
    Value counterK;
    int64_t lowerK = 0;
  } scatterSource;
  int64_t iterations = 0;                // tables: the iterations evaluated
  std::string where;                     // "nest N of F"
  std::string summary;                   // what was read and checked, for the remark
};

/// The default largest domain, in iterations, that the tables are built for.
constexpr int64_t kDefaultRecordTableBudget = int64_t(1) << 20;

/// The GEMM of the nest whose outermost loop is `anchor`, from its record in `file`, or a
/// refusal in `why` that names the nest once it is found. Nothing is changed. A record whose
/// every loop is a batch loop and whose I, J and K have one value each (an element-wise nest:
/// one multiply-accumulate per iteration) is taken only with `allowScalarElementwise`
/// (RecordDrivenOptions::allowScalarElementwise), and refused with that reason without it.
FailureOr<RecordDrivenGemm> analyzeRecordDrivenNest(const NestRecordFile &file, const BoundNests &bound,
                                                    Operation *anchor, unsigned indexWidth, int64_t tableBudget,
                                                    bool allowScalarElementwise, std::string &why);

} // namespace mlir::systolic

#endif // SYSTOLIC_NESTRECORDLOWERING_H
