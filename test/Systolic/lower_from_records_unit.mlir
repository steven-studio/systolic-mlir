// --systolic-lower-from-records on a GEMM one of whose coordinates has one value and no loop
// (Systolic/NestRecordChecks.h, RecordAtNest::unitAxes), and on a batch loop that is not the
// nest's outermost (RecordAtNest::batched; Systolic/NestRecordLowering.h).
//
// A reduction of one term, C[i][j] += A[i][0] * B[0][j], is a GEMM with K = 1; a product of one
// row has M = 1, of one column N = 1. The recognizer's family over the nest's counters leaves
// that axis empty, its coordinates are verified exact, and the record is VERIFIED_NOT_MAPPED
// only because "axis K has 0 levels, and a box has one". The lowering reads the nest's loops,
// which are the record's levels, and takes the coordinate without a level as one value: a loop
// that is not there, from 0 to 1, whose counter no index reads. A loop of the nest that the
// record has no level for (for k = 2; k < 3; the tile loop and the window of a tiling of one
// row) must run exactly once, which is not taken from the record: its bounds are evaluated at
// every point of the loops around it.
//
// A batch loop among the GEMM's loops (@gemv_mid: per j a matrix-vector product, j between the
// loops of I and K) is emitted outermost with the others, which moves it out of the loops
// around it. When the nest's C reads its counter in a dimension of its own, no two of its
// iterations write one cell, so every cell's contributions are of one iteration and keep their
// order. @rank1_shared's C reads its batch loop together with I (C[i + k][j]): one cell at
// several k, which its record says (two logical outputs may share a cell of C). Such a loop is
// moved only when every cell still gets its contributions in the nest's order, which the
// lowering evaluates at every iteration of the nest, with the loop run upward and, where that
// fails, downward. A cell (r, j) of @rank1_shared gets its contributions with i ascending, so
// k descending: the batch loop is run downward. @rank1_upward is the same update in the loops
// j, k, i with C[i - k + 7][j]: a cell gets its contributions with k ascending, and the batch
// loop is run upward. @batch_in_k's batch loop is inside the loop of K, and a cell gets its
// contributions in the order (kk, p): with p around the GEMM, upward or downward, it would be
// (p, kk), and the nest is left as it is.
//
// The functions are as systolic-cfront translates test/SystolicCC/affine_k1.c,
// affine_tiled_min.c and affine_skewed_views.c, and five more; Inputs/
// lower_from_records_unit.json is what gemm-opt-mlir's `gemm-opt` says of this file (every pair
// of roots authorized, 64-bit index, four candidates a group).
//
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/lower_from_records_unit.json report=true" -o %t.mlir 2>&1 | FileCheck %s --check-prefix=REMARK
// REMARK: remark: GEMM 4x4x1 of nest 0 of k1_const lowered from its record as 1 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; K has one value and no loop)
// REMARK: remark: GEMM 4x4x1 of nest 0 of k1_loop lowered from its record as 1 exact region(s) (formulas: {{.*}}; K has one value and no loop)
// REMARK: remark: GEMM 1x5x6 of nest 0 of m1_t4 lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; I has one value and no loop)
// REMARK: remark: GEMM 4x4x1 of nest 0 of k1_batched lowered from its record as 1 exact region(s) (formulas: {{.*}}; K has one value and no loop){{.*}}, batched: 2 batch iteration(s) of 1 batch loop(s)
// REMARK: remark: GEMM 8x1x8 of nest 0 of gemv_mid lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; J has one value and no loop; 1 batch loop(s) from among the GEMM's loops now around it, each read by C in a dimension of its own){{.*}}, batched: 8 batch iteration(s) of 1 batch loop(s)
// REMARK: remark: GEMM 8x8x1 of nest 0 of rank1_shared lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; K has one value and no loop; 1 batch loop(s) from among the GEMM's loops now around it, every cell's contributions in the nest's order at each of the nest's iterations, batch loop 0 run downward for that){{.*}}, batched: 8 batch iteration(s) of 1 batch loop(s)
// REMARK: remark: GEMM 8x1x6 of nest 0 of matvec lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; J has one value and no loop)
// REMARK: remark: GEMM 1x1x6 of nest 0 of dot lowered from its record as 1 exact region(s) (formulas: {{.*}}; I has one value and no loop; J has one value and no loop)
// REMARK: remark: GEMM 8x8x1 of nest 0 of rank1_upward lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; K has one value and no loop; 1 batch loop(s) from among the GEMM's loops now around it, every cell's contributions in the nest's order at each of the nest's iterations){{.*}}, batched: 8 batch iteration(s) of 1 batch loop(s)
// REMARK: remark: GEMM not lowered from its record: nest 0 of batch_in_k: batch loop 0 of the nest is inside a loop of the GEMM, and two of its iterations write one cell of C: with the loop around the GEMM, upward or downward, that cell's contributions would come in another order than the nest's
//
// The column of A and the row of B the one term reads are views of one column and one row;
// @k1_loop's are at its loop's one value, 2. @gemv_mid's batch loop is outermost, and its
// operands are views at its counter: C's 9 elements further on for each j (a row and a
// column), B's one. @rank1_shared's batch loop is outermost too, and run downward: the emitted
// loop's counter b stands for k = 7 - b, at which A's column, B's row and C's window are read.
// @rank1_upward's is run upward: A's column is read at the loop's counter itself.
// @batch_in_k stays as it is.
// RUN: FileCheck %s --check-prefix=IR --input-file=%t.mlir
// C[i + j][j] is 8 (i + j) + j: 9 elements further on for each j.
// IR:       #[[UP:map[0-9]*]] = affine_map<(d0) -> (d0)>
// IR:       affine_map<(d0) -> (d0 * 9)>
// IR:       #[[DOWN:map[0-9]*]] = affine_map<(d0) -> (-d0 + 7)>
// IR-LABEL: func.func @k1_const(
// IR-NOT:   affine.for
// IR:       memref.reinterpret_cast %{{.*}} to offset: [0], sizes: [4, 1], strides: [4, 1]
// IR:       memref.reinterpret_cast %{{.*}} to offset: [0], sizes: [1, 4], strides: [1, 1]
// IR:       systolic.matmul_tile {{.*}} m = 4 n = 4 k = 1
// IR-LABEL: func.func @k1_loop(
// IR-NOT:   affine.for
// IR:       memref.reinterpret_cast %{{.*}} to offset: [2], sizes: [4, 1], strides: [4, 1]
// IR:       memref.reinterpret_cast %{{.*}} to offset: [8], sizes: [1, 4], strides: [1, 1]
// IR:       systolic.matmul_tile {{.*}} m = 4 n = 4 k = 1
// IR-LABEL: func.func @m1_t4(
// IR-NOT:   affine.for
// IR:       systolic.matmul_tile {{.*}} m = 1 n = {{[0-9]+}} k = 6
// IR-LABEL: func.func @k1_batched(
// IR:       affine.for %{{.*}} = 0 to 2 {
// IR:         systolic.matmul_tile {{.*}} m = 4 n = 4 k = 1
// IR-LABEL: func.func @gemv_mid(
// IR:       affine.for %{{.*}} = 0 to 8 {
// IR-NEXT:    %{{.*}} = affine.apply
// IR-NEXT:    memref.subview %{{.*}}[%{{.*}}, 0] [8, 8] [1, 1] : memref<15x8xf32>
// IR:         memref.reinterpret_cast %{{.*}} to offset: [%{{.*}}], sizes: [8, 1], strides: [8, 1] : memref<8x8xf32>
// IR:         memref.reinterpret_cast %{{.*}} to offset: [%{{.*}}], sizes: [8, 1], strides: [8, 1] : memref<15x8xf32>
// IR:         systolic.matmul_tile {{.*}} n = 1 k = 8
// IR-NOT:     affine.for
// IR-LABEL: func.func @rank1_shared(
// IR:       affine.for %[[B:.*]] = 0 to 8 {
// IR-NEXT:    %[[K:.*]] = affine.apply #[[DOWN]](%[[B]])
// IR-NEXT:    memref.reinterpret_cast %{{.*}} to offset: [%[[K]]], sizes: [8, 1], strides: [8, 1] : memref<8x8xf32>
// IR:         memref.subview %{{.*}}[%[[K]], 0] [8, 8] [1, 1] : memref<15x8xf32>
// IR:         systolic.matmul_tile {{.*}} m = 8 n = 8 k = 1
// IR-NOT:     affine.for
// IR-LABEL: func.func @k_repeat(
// IR-LABEL: func.func @matvec(
// IR-NOT:   affine.for
// IR:       systolic.matmul_tile {{.*}} n = 1 k = 6
// IR-LABEL: func.func @dot(
// IR-NOT:   affine.for
// IR:       systolic.matmul_tile {{.*}} m = 1 n = 1 k = 6
// IR-LABEL: func.func @rank1_upward(
// IR:       affine.for %[[U:.*]] = 0 to 8 {
// IR-NEXT:    %[[KU:.*]] = affine.apply #[[UP]](%[[U]])
// IR-NEXT:    memref.reinterpret_cast %{{.*}} to offset: [%[[KU]]], sizes: [8, 1], strides: [8, 1] : memref<8x8xf32>
// IR:         systolic.matmul_tile {{.*}} m = 8 n = 8 k = 1
// IR-NOT:     affine.for
// IR-LABEL: func.func @batch_in_k(
// IR:       affine.for %{{.*}} = 0 to 4 {
// IR-NEXT:    affine.for %{{.*}} = 0 to 3 {
// IR-NOT:   systolic.matmul_tile
//
// Outputs that may share a cell are read with a batch only: @k1_const's record (line 2 of the
// file), which has no batch level, saying so besides is refused by the gate for it.
// RUN: sed '2s/"axis K has 0 levels, and a box has one"/"axis K has 0 levels, and a box has one","two logical outputs may share a cell of C: said here"/' %S/Inputs/lower_from_records_unit.json > %t.nobatch.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.nobatch.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NOBATCH
// NOBATCH: remark: GEMM not lowered from its record: nest 0 of k1_const: the record's status is VERIFIED_NOT_MAPPED: two logical outputs may share a cell of C: said here
//
// @k_repeat's loop of K runs four times and nothing reads it: no loop that runs once. Its own
// record has a level of K, which no index reads (refused as before); with @k1_const's record on
// its binding (edit_nest_records.py transplant-NAME), which has no level of K, every check of
// the record passes, and the nest has a loop too many that runs more than once.
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/lower_from_records_unit.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=REPEAT
// REPEAT: remark: GEMM not lowered from its record: nest 0 of k_repeat: the view of A has the element stride 0 along K, and an explicit view takes positive strides
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/lower_from_records_unit.json transplant-k_repeat %S/Inputs/lower_from_records_unit.json k1_const > %t.repeat.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.repeat.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=ONCE
// ONCE: remark: GEMM not lowered from its record: nest 0 of k_repeat: the nest has more than 2 loops that run more than once, and 2 of the record's coordinates I, J and K have a level
//
// The record of @k1_const (line 2 of the file) edited. The column of A the record names must
// be the one the nest reads (here column 1 for the nest's 0):
// RUN: sed '2s/"constant":0,"form":"0"/"constant":1,"form":"1"/' %S/Inputs/lower_from_records_unit.json > %t.column.json
// RUN: not cmp -s %S/Inputs/lower_from_records_unit.json %t.column.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.column.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=COLUMN
// COLUMN: remark: GEMM not lowered from its record: nest 0 of k1_const: dimension 1 of the record's view of A is not the nest's index
// A record that is not mapped for another reason is refused by the gate, as before:
// RUN: sed '2s/"axis K has 0 levels, and a box has one"/"another reason"/' %S/Inputs/lower_from_records_unit.json > %t.other.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.other.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=OTHER
// OTHER: remark: GEMM not lowered from its record: nest 0 of k1_const: the record's status is VERIFIED_NOT_MAPPED: another reason
// And so is one whose refusal says that K has no level while its axes give K one:
// RUN: sed '2s/"K":\[\],"P":\[\]/"K":[1],"P":[]/' %S/Inputs/lower_from_records_unit.json > %t.axes.json
// RUN: not cmp -s %S/Inputs/lower_from_records_unit.json %t.axes.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.axes.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=AXES
// AXES: remark: GEMM not lowered from its record: nest 0 of k1_const: the record's status is VERIFIED_NOT_MAPPED: axis K has 0 levels, and a box has one

// @k1_const: C[i][j] += A[i][0] * B[0][j]: a reduction of one term, and no loop of K
func.func @k1_const(%A: memref<4x4xf32> {llvm.noalias}, %B: memref<1x4xf32> {llvm.noalias}, %C: memref<4x4xf32> {llvm.noalias}) {
  affine.for %i = 0 to 4 {
    affine.for %j = 0 to 4 {
      %t0 = affine.load %C[%i, %j] : memref<4x4xf32>
      %t1 = affine.load %A[%i, 0] : memref<4x4xf32>
      %t2 = affine.load %B[0, %j] : memref<1x4xf32>
      %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
      %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
      affine.store %t4, %C[%i, %j] : memref<4x4xf32>
    }
  }
  func.return
}

// @k1_loop: for (k = 2; k < 3): a loop of K that runs once, which the record has no level for
func.func @k1_loop(%A: memref<4x4xf32> {llvm.noalias}, %B: memref<3x4xf32> {llvm.noalias}, %C: memref<4x4xf32> {llvm.noalias}) {
  affine.for %i = 0 to 4 {
    affine.for %j = 0 to 4 {
      affine.for %k = 2 to 3 {
        %t0 = affine.load %C[%i, %j] : memref<4x4xf32>
        %t1 = affine.load %A[%i, %k] : memref<4x4xf32>
        %t2 = affine.load %B[%k, %j] : memref<3x4xf32>
        %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
        %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
        affine.store %t4, %C[%i, %j] : memref<4x4xf32>
      }
    }
  }
  func.return
}

// @m1_t4: a tiling of one row: the tile loop and its window each run once, and I has no level
func.func @m1_t4(%A: memref<1x6xf32> {llvm.noalias}, %B: memref<6x5xf32> {llvm.noalias}, %C: memref<1x5xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 1 step 4 {
    affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 4, 1)>(%ii) {
      affine.for %j = 0 to 5 {
        affine.for %k = 0 to 6 {
          %t0 = affine.load %C[%i, %j] : memref<1x5xf32>
          %t1 = affine.load %A[%i, %k] : memref<1x6xf32>
          %t2 = affine.load %B[%k, %j] : memref<6x5xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%i, %j] : memref<1x5xf32>
        }
      }
    }
  }
  func.return
}

// @k1_batched: C[b][i][j] += A[b][i][0] * B[b][0][j]: one term per cell in each batch
func.func @k1_batched(%A: memref<2x4x4xf32> {llvm.noalias}, %B: memref<2x4x4xf32> {llvm.noalias}, %C: memref<2x4x4xf32> {llvm.noalias}) {
  affine.for %b = 0 to 2 {
    affine.for %i = 0 to 4 {
      affine.for %j = 0 to 4 {
        %t0 = affine.load %C[%b, %i, %j] : memref<2x4x4xf32>
        %t1 = affine.load %A[%b, %i, 0] : memref<2x4x4xf32>
        %t2 = affine.load %B[%b, 0, %j] : memref<2x4x4xf32>
        %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
        %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
        affine.store %t4, %C[%b, %i, %j] : memref<2x4x4xf32>
      }
    }
  }
  func.return
}

// @gemv_mid: C[i + j][j] += A[i + j][k] * B[k][j]: per j a matrix-vector product (J has one
// value), j the batch loop, between the loops of I and K; C reads j alone in its dimension 1
func.func @gemv_mid(%A: memref<15x8xf32> {llvm.noalias}, %B: memref<8x8xf32> {llvm.noalias}, %C: memref<15x8xf32> {llvm.noalias}) {
  affine.for %i = 0 to 8 {
    affine.for %j = 0 to 8 {
      affine.for %k = 0 to 8 {
        %t0 = affine.load %C[%i + %j, %j] : memref<15x8xf32>
        %t1 = affine.load %A[%i + %j, %k] : memref<15x8xf32>
        %t2 = affine.load %B[%k, %j] : memref<8x8xf32>
        %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
        %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
        affine.store %t4, %C[%i + %j, %j] : memref<15x8xf32>
      }
    }
  }
  func.return
}

// @rank1_shared: C[i + k][j] += A[i][k] * B[k][j]: per k a rank-1 update (K has one value), k
// the batch loop, innermost; C reads k together with i, so two iterations of k write one cell
func.func @rank1_shared(%A: memref<8x8xf32> {llvm.noalias}, %B: memref<8x8xf32> {llvm.noalias}, %C: memref<15x8xf32> {llvm.noalias}) {
  affine.for %i = 0 to 8 {
    affine.for %j = 0 to 8 {
      affine.for %k = 0 to 8 {
        %t0 = affine.load %C[%i + %k, %j] : memref<15x8xf32>
        %t1 = affine.load %A[%i, %k] : memref<8x8xf32>
        %t2 = affine.load %B[%k, %j] : memref<8x8xf32>
        %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
        %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
        affine.store %t4, %C[%i + %k, %j] : memref<15x8xf32>
      }
    }
  }
  func.return
}

// @k_repeat: C[i][j] += A[i][0] * B[0][j] under a loop of four iterations that nothing reads
func.func @k_repeat(%A: memref<4x4xf32> {llvm.noalias}, %B: memref<1x4xf32> {llvm.noalias}, %C: memref<4x4xf32> {llvm.noalias}) {
  affine.for %i = 0 to 4 {
    affine.for %j = 0 to 4 {
      affine.for %k = 0 to 4 {
        %t0 = affine.load %C[%i, %j] : memref<4x4xf32>
        %t1 = affine.load %A[%i, 0] : memref<4x4xf32>
        %t2 = affine.load %B[0, %j] : memref<1x4xf32>
        %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
        %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
        affine.store %t4, %C[%i, %j] : memref<4x4xf32>
      }
    }
  }
  func.return
}

// @matvec: C[i][0] += A[i][k] * B[k][0]: one column
func.func @matvec(%A: memref<8x6xf32> {llvm.noalias}, %B: memref<6x1xf32> {llvm.noalias}, %C: memref<8x1xf32> {llvm.noalias}) {
  affine.for %i = 0 to 8 {
    affine.for %k = 0 to 6 {
      %t0 = affine.load %C[%i, 0] : memref<8x1xf32>
      %t1 = affine.load %A[%i, %k] : memref<8x6xf32>
      %t2 = affine.load %B[%k, 0] : memref<6x1xf32>
      %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
      %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
      affine.store %t4, %C[%i, 0] : memref<8x1xf32>
    }
  }
  func.return
}

// @dot: C[0][0] += A[0][k] * B[k][0]: one row and one column
func.func @dot(%A: memref<1x6xf32> {llvm.noalias}, %B: memref<6x1xf32> {llvm.noalias}, %C: memref<1x1xf32> {llvm.noalias}) {
  affine.for %k = 0 to 6 {
    %t0 = affine.load %C[0, 0] : memref<1x1xf32>
    %t1 = affine.load %A[0, %k] : memref<1x6xf32>
    %t2 = affine.load %B[%k, 0] : memref<6x1xf32>
    %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
    %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
    affine.store %t4, %C[0, 0] : memref<1x1xf32>
  }
  func.return
}

// @rank1_upward: C[i - k + 7][j] += A[i][k] * B[k][j] in the loops j, k, i: per k a rank-1
// update, k between the loops of J and I, and one cell at several k; a cell gets its
// contributions with k ascending (i = k + r - 7), the order of k around the GEMM, upward
func.func @rank1_upward(%A: memref<8x8xf32> {llvm.noalias}, %B: memref<8x8xf32> {llvm.noalias}, %C: memref<15x8xf32> {llvm.noalias}) {
  affine.for %j = 0 to 8 {
    affine.for %k = 0 to 8 {
      affine.for %i = 0 to 8 {
        %t0 = affine.load %C[%i - %k + 7, %j] : memref<15x8xf32>
        %t1 = affine.load %A[%i, %k] : memref<8x8xf32>
        %t2 = affine.load %B[%k, %j] : memref<8x8xf32>
        %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
        %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
        affine.store %t4, %C[%i - %k + 7, %j] : memref<15x8xf32>
      }
    }
  }
  func.return
}

// @batch_in_k: C[i + p][j] += A[p][i][kk] * B[p][kk][j]: the batch loop p inside the loop of K,
// and C reads p together with i: a cell gets its contributions in the order (kk, p) in the
// nest, and with p around the GEMM in the order (p, kk), upward or downward
func.func @batch_in_k(%A: memref<3x4x4xf32> {llvm.noalias}, %B: memref<3x4x4xf32> {llvm.noalias}, %C: memref<6x4xf32> {llvm.noalias}) {
  affine.for %kk = 0 to 4 {
    affine.for %p = 0 to 3 {
      affine.for %i = 0 to 4 {
        affine.for %j = 0 to 4 {
          %t0 = affine.load %C[%i + %p, %j] : memref<6x4xf32>
          %t1 = affine.load %A[%p, %i, %kk] : memref<3x4x4xf32>
          %t2 = affine.load %B[%p, %kk, %j] : memref<3x4x4xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%i + %p, %j] : memref<6x4xf32>
        }
      }
    }
  }
  func.return
}
