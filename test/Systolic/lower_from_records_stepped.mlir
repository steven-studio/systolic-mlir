// --systolic-lower-from-records on loops that step by more than one (Systolic/
// NestRecordChecks.h, RecordAtNest::stepped; Systolic/NestRecordLowering.h). The recognizer
// verifies the coordinates of such a nest over an order whose level has a stride (the values
// lower, lower + stride, ...), and the record's level carries it; the domain then has a
// guard, which is the record's only refusal besides those of a batch, and whose text nothing
// reads. The lowering reads each loop's step from the nest, takes the record only when every
// level's stride is its loop's step and the level takes the loop's values, and the
// coordinate's ordinal y is then (counter - lower) / step: an operand's view has the stride
// (coefficient * step) along it. The functions are systolic-cfront's translations of
// test/SystolicCC/downward.c and affine_batched.c; Inputs/lower_from_records_stepped.json is
// what gemm-opt-mlir's `gemm-opt` says of this file (every pair of roots authorized, 64-bit
// index, four candidates a group).
//
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/lower_from_records_stepped.json report=true" -o %t.mlir 2>&1 | FileCheck %s --check-prefix=REMARK
// REMARK: remark: GEMM 3x8x8 of nest 0 of up_i_step2 lowered from its record as {{[0-9]+}} exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; the loop of I steps by 2)
// REMARK: remark: GEMM 8x3x8 of nest 0 of dn_mixed lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; the loop of I steps by 2)
// REMARK: remark: GEMM 4x4x4 of nest 0 of bat_step lowered from its record as 1 exact region(s) {{.*}}, batched: 3 batch iteration(s) of 1 batch loop(s); the enclosing loops run it 3 time(s)
//
// Rows 1, 3 and 5 of A and of C: a subview from row 1 with stride 2. The batch loop keeps
// its step.
// RUN: FileCheck %s --check-prefix=IR --input-file=%t.mlir
// IR-LABEL: func.func @up_i_step2(
// IR:       memref.subview %{{.*}}[1, 0] [3, 8] [2, 1]
// IR:       systolic.matmul_tile
// IR-LABEL: func.func @bat_step(
// IR:       affine.for %{{.*}} = 1 to 7 step 2 {
// IR:         systolic.matmul_tile
//
// The level's stride must be the loop's step: the same records with the stride of the first
// level taken out say a level that takes every value, which the loop does not.
// RUN: sed 's/,"stride":2//' %S/Inputs/lower_from_records_stepped.json > %t.nostride.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.nostride.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NOSTRIDE
// NOSTRIDE-NOT: lowered from its record as
// NOSTRIDE: remark: GEMM not lowered from its record: nest 0 of up_i_step2: the record's status is VERIFIED_NOT_MAPPED: the domain has a guard, so it is no box
// And with another stride than the loop's step it is refused where the level is compared with
// the loop.
// RUN: sed 's/,"stride":2/,"stride":3/' %S/Inputs/lower_from_records_stepped.json > %t.other.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.other.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=OTHER
// OTHER: remark: GEMM not lowered from its record: nest 0 of up_i_step2: level 0 of the record has the stride 3, and loop 0 of the nest steps by 2

// @up_i_step2: for (i = 1; i < 6; i += 2): rows 1, 3 and 5
func.func @up_i_step2(%A: memref<6x8xf32> {llvm.noalias}, %B: memref<8x8xf32> {llvm.noalias}, %C: memref<6x8xf32> {llvm.noalias}) {
  affine.for %i = 1 to 6 step 2 {
    affine.for %j = 0 to 8 {
      affine.for %k = 0 to 8 {
        %t0 = affine.load %C[%i, %j] : memref<6x8xf32>
        %t1 = affine.load %A[%i, %k] : memref<6x8xf32>
        %t2 = affine.load %B[%k, %j] : memref<8x8xf32>
        %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
        %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
        affine.store %t4, %C[%i, %j] : memref<6x8xf32>
      }
    }
  }
  func.return
}

// @dn_mixed: i += 2, and j from 7 down by 3 (the front end counts it upward and reads 7 - 3 jj)
func.func @dn_mixed(%A: memref<15x8xf32> {llvm.noalias}, %B: memref<8x8xf32> {llvm.noalias}, %C: memref<15x8xf32> {llvm.noalias}) {
  affine.for %i = 0 to 16 step 2 {
    affine.for %j = 0 to 3 {
      affine.for %k = 0 to 8 {
        %t0 = affine.load %C[%i, (7 - %j * 3)] : memref<15x8xf32>
        %t1 = affine.load %A[%i, %k] : memref<15x8xf32>
        %t2 = affine.load %B[%k, (7 - %j * 3)] : memref<8x8xf32>
        %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
        %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
        affine.store %t4, %C[%i, (7 - %j * 3)] : memref<15x8xf32>
      }
    }
  }
  func.return
}

// @bat_step: a batch loop that steps by 2
func.func @bat_step(%A: memref<6x4x4xf32> {llvm.noalias}, %B: memref<6x4x4xf32> {llvm.noalias}, %C: memref<6x4x4xf32> {llvm.noalias}) {
  affine.for %b = 1 to 7 step 2 {
    affine.for %i = 0 to 4 {
      affine.for %j = 0 to 4 {
        affine.for %k = 0 to 4 {
          %t0 = affine.load %C[%b, %i, %j] : memref<6x4x4xf32>
          %t1 = affine.load %A[%b, %i, %k] : memref<6x4x4xf32>
          %t2 = affine.load %B[%b, %k, %j] : memref<6x4x4xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%b, %i, %j] : memref<6x4x4xf32>
        }
      }
    }
  }
  func.return
}
