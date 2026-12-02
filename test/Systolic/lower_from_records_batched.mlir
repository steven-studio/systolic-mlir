// --systolic-lower-from-records on batched GEMMs (Systolic/NestRecordLowering.h,
// RecordDrivenGemm::batchLoops). The record of such a nest is VERIFIED_NOT_MAPPED for its batch
// coordinate alone (axis P; Systolic/NestRecordChecks.h, isBatchRefusal): the fold, the
// coordinates and the views are verified at the symbolic tier as for a box. The lowering
// keeps the batch loops, the nest's outermost, as they are, and lowers inside them the GEMM
// of one of their iterations: each operand a view of its memref at the batch loops'
// counters. A batch loop among the GEMM's loops (@bat_mid, inside the loop of I) is emitted
// outermost as well, which moves it out of the loops around it: taken when the nest's C reads
// its counter in a dimension of its own, so that no two of its iterations write one cell and
// every cell's sum keeps its order; where two of its iterations may write one cell, only when
// the order is kept at every iteration of the nest (lower_from_records_unit.mlir,
// @rank1_shared and @batch_in_k). The functions are systolic-cfront's translations of test/SystolicCC/
// affine_batched.c; Inputs/lower_from_records_batched.json is what gemm-opt-mlir's
// `gemm-opt` says of this file (every pair of roots authorized, 64-bit index).
//
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/lower_from_records_batched.json report=true" -o %t.mlir 2>&1 | FileCheck %s --check-prefix=REMARK
// REMARK: remark: GEMM 4x4x4 of nest 0 of bat lowered from its record as 1 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic){{.*}}, batched: 2 batch iteration(s) of 1 batch loop(s); the enclosing loops run it 2 time(s)
// REMARK: remark: GEMM 4x4x4 of nest 0 of bat_two lowered from its record as 1 exact region(s) {{.*}}, batched: 6 batch iteration(s) of 2 batch loop(s); the enclosing loops run it 6 time(s)
// REMARK: remark: GEMM 4x4x4 of nest 0 of bat_inner lowered from its record as 1 exact region(s) {{.*}}, batched: 2 batch iteration(s) of 1 batch loop(s)
// REMARK: remark: GEMM 4x4x4 of nest 0 of bat_down lowered from its record as 1 exact region(s) {{.*}}, batched: 4 batch iteration(s) of 1 batch loop(s)
// REMARK: remark: GEMM 8x8x8 of nest 0 of bat_tr_neg lowered from its record as {{[0-9]+}} exact region(s) {{.*}}, batched: 2 batch iteration(s) of 1 batch loop(s)
// A batch loop inside the loop of I, which C[b][i][j] reads in its dimension 0 alone: moved out.
// REMARK: remark: GEMM 8x8x8 of nest 0 of bat_mid lowered from its record as 1 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; 1 batch loop(s) from among the GEMM's loops now around it, each read by C in a dimension of its own){{.*}}, batched: 3 batch iteration(s) of 1 batch loop(s)
//
// The batch loop is there again, around the tiles; the operands are subviews at its counter.
// RUN: FileCheck %s --check-prefix=IR --input-file=%t.mlir
// IR-LABEL: func.func @bat(
// IR:       affine.for %{{.*}} = 0 to 2 {
// IR:         memref.subview %{{.*}}[%{{.*}}, 0, 0] [1, 4, 4] [1, 1, 1]
// IR:         systolic.matmul_tile
// IR-LABEL: func.func @bat_two(
// IR:       affine.for %{{.*}} = 0 to 2 {
// IR-NEXT:    affine.for %{{.*}} = 0 to 3 {
// IR:           systolic.matmul_tile
// IR-LABEL: func.func @bat_mid(
// IR:       affine.for %{{.*}} = 0 to 3 {
// IR-NEXT:    %{{.*}} = affine.apply
// IR-NEXT:    memref.subview %{{.*}}[%{{.*}}, 0, 0] [1, 8, 8] [1, 1, 1]
// IR:         systolic.matmul_tile {{.*}} m = 8 n = 8 k = 8
// IR-NOT:     affine.for
//
// Without the batch refusals being the only ones the record is refused as before: here the
// same records with one more refusal in the first nest's, which is the one the gate names.
// RUN: sed "s/\"the family has a batch coordinate (axis P), and batches are not mapped\"/\"the family has a batch coordinate (axis P), and batches are not mapped\",\"another reason\"/" %S/Inputs/lower_from_records_batched.json > %t.more.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.more.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=MORE
// MORE: remark: GEMM not lowered from its record: nest 0 of bat: the record's status is VERIFIED_NOT_MAPPED: another reason
// MORE-NOT: lowered from its record as

// @bat: C[b][i][j] += A[b][i][k] * B[b][k][j]: one batch loop, outermost
func.func @bat(%A: memref<2x4x4xf32> {llvm.noalias}, %B: memref<2x4x4xf32> {llvm.noalias}, %C: memref<2x4x4xf32> {llvm.noalias}) {
  affine.for %b = 0 to 2 {
    affine.for %i = 0 to 4 {
      affine.for %j = 0 to 4 {
        affine.for %k = 0 to 4 {
          %t0 = affine.load %C[%b, %i, %j] : memref<2x4x4xf32>
          %t1 = affine.load %A[%b, %i, %k] : memref<2x4x4xf32>
          %t2 = affine.load %B[%b, %k, %j] : memref<2x4x4xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%b, %i, %j] : memref<2x4x4xf32>
        }
      }
    }
  }
  func.return
}

// @bat_two: two batch loops, p and q
func.func @bat_two(%A: memref<2x3x4x4xf32> {llvm.noalias}, %B: memref<2x3x4x4xf32> {llvm.noalias}, %C: memref<2x3x4x4xf32> {llvm.noalias}) {
  affine.for %p = 0 to 2 {
    affine.for %q = 0 to 3 {
      affine.for %i = 0 to 4 {
        affine.for %j = 0 to 4 {
          affine.for %k = 0 to 4 {
            %t0 = affine.load %C[%p, %q, %i, %j] : memref<2x3x4x4xf32>
            %t1 = affine.load %A[%p, %q, %i, %k] : memref<2x3x4x4xf32>
            %t2 = affine.load %B[%p, %q, %k, %j] : memref<2x3x4x4xf32>
            %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
            %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
            affine.store %t4, %C[%p, %q, %i, %j] : memref<2x3x4x4xf32>
          }
        }
      }
    }
  }
  func.return
}

// @bat_inner: A[i][p][k]: the batch counter in the middle dimension of A
func.func @bat_inner(%A: memref<4x2x4xf32> {llvm.noalias}, %B: memref<2x4x4xf32> {llvm.noalias}, %C: memref<2x4x4xf32> {llvm.noalias}) {
  affine.for %p = 0 to 2 {
    affine.for %i = 0 to 4 {
      affine.for %j = 0 to 4 {
        affine.for %k = 0 to 4 {
          %t0 = affine.load %C[%p, %i, %j] : memref<2x4x4xf32>
          %t1 = affine.load %A[%i, %p, %k] : memref<4x2x4xf32>
          %t2 = affine.load %B[%p, %k, %j] : memref<2x4x4xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%p, %i, %j] : memref<2x4x4xf32>
        }
      }
    }
  }
  func.return
}

// @bat_down: the batch dimension read downward, [3 - b]
func.func @bat_down(%A: memref<4x4x4xf32> {llvm.noalias}, %B: memref<4x4x4xf32> {llvm.noalias}, %C: memref<4x4x4xf32> {llvm.noalias}) {
  affine.for %b = 0 to 4 {
    affine.for %i = 0 to 4 {
      affine.for %j = 0 to 4 {
        affine.for %k = 0 to 4 {
          %t0 = affine.load %C[(3 - %b), %i, %j] : memref<4x4x4xf32>
          %t1 = affine.load %A[(3 - %b), %i, %k] : memref<4x4x4xf32>
          %t2 = affine.load %B[(3 - %b), %k, %j] : memref<4x4x4xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[(3 - %b), %i, %j] : memref<4x4x4xf32>
        }
      }
    }
  }
  func.return
}

// @bat_tr_neg: C[b][i][7 - j] and A[b][k][i]: C runs downward along J and A is transposed
func.func @bat_tr_neg(%A: memref<2x8x8xf32> {llvm.noalias}, %B: memref<2x8x8xf32> {llvm.noalias}, %C: memref<2x8x8xf32> {llvm.noalias}) {
  affine.for %b = 0 to 2 {
    affine.for %i = 0 to 8 {
      affine.for %j = 0 to 8 {
        affine.for %k = 0 to 8 {
          %t0 = affine.load %C[%b, %i, (7 - %j)] : memref<2x8x8xf32>
          %t1 = affine.load %A[%b, %k, %i] : memref<2x8x8xf32>
          %t2 = affine.load %B[%b, %k, %j] : memref<2x8x8xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%b, %i, (7 - %j)] : memref<2x8x8xf32>
        }
      }
    }
  }
  func.return
}

// @bat_mid: the batch loop inside the loop of I: no batch loop is outermost. C reads b in its
// dimension 0, alone.
func.func @bat_mid(%A: memref<3x8x8xf32> {llvm.noalias}, %B: memref<3x8x8xf32> {llvm.noalias}, %C: memref<3x8x8xf32> {llvm.noalias}) {
  affine.for %i = 0 to 8 {
    affine.for %b = 0 to 3 {
      affine.for %j = 0 to 8 {
        affine.for %k = 0 to 8 {
          %t0 = affine.load %C[%b, %i, %j] : memref<3x8x8xf32>
          %t1 = affine.load %A[%b, %i, %k] : memref<3x8x8xf32>
          %t2 = affine.load %B[%b, %k, %j] : memref<3x8x8xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%b, %i, %j] : memref<3x8x8xf32>
        }
      }
    }
  }
  func.return
}
