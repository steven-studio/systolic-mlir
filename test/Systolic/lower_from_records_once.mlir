// --systolic-lower-from-records on nests that are a band of three loops once what is not a
// loop of the band is seen for what it is (Systolic/NestRecordLowering.h). The functions are
// systolic-cfront's translations of C functions of test/SystolicCC (affine_tiled_min.c,
// affine_mapping.c, affine_skewed_views.c); Inputs/lower_from_records_once.json is what the
// recognizer outside this project says of this file (gemm-opt-mlir's `gemm-opt`, roots 0/2
// and 1/2 and 0/1 authorized, 64-bit index): five VERIFIED boxes of three levels, and one
// nest it does not map.
//
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/lower_from_records_once.json report=true" -o %t.mlir 2>&1 | FileCheck %s --check-prefix=REMARK
//
// A loop that runs exactly once whatever the loops around it are at is no loop of the band:
// its counter is its lower bound, an affine form of the band's counters. That it runs once
// is checked here, at every point of the loops around it, and not taken from the record.
// REMARK: remark: GEMM 3x5x6 of nest 0 of m3_t4 lowered from its record as {{[0-9]+}} exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic)
// REMARK: remark: GEMM 16x5x6 of nest 0 of m16_t1 lowered from its record as {{[0-9]+}} exact region(s) (formulas:
// REMARK: remark: GEMM 8x8x8 of nest 0 of runs_once lowered from its record as {{[0-9]+}} exact region(s) (tables: the nest's own addresses at its 512 iterations
//
// An explicit view takes positive element strides. A coordinate along which one runs
// downward is counted the other way in every operand, which for K is another order of the
// sum (these nests carry reassoc).
// REMARK: remark: GEMM 4x4x4 of nest 0 of sv_skew_negative lowered from its record as 1 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; K counted downward)
// REMARK: remark: GEMM 4x4x4 of nest 0 of sv_axa_rev_skew lowered from its record as 1 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; K counted downward)
//
// A tile loop that runs more than once is a loop of the nest. The recognizer does not map
// such a nest, and the record's status refuses it before the nest is looked at.
// REMARK: remark: GEMM not lowered from its record: nest 0 of m10_t4: the record's status is VERIFIED_NOT_MAPPED
//
// RUN: grep -c "systolic.matmul_tile" %t.mlir | FileCheck %s --check-prefix=TILES
// TILES: {{^[1-9][0-9]*$}}
// The nest that is left is left as it is.
// RUN: FileCheck %s --check-prefix=LEFT --input-file=%t.mlir
// LEFT-LABEL: func.func @m10_t4
// LEFT: affine.for %{{.*}} = 0 to 10 step 4
// LEFT-NOT: systolic.matmul_tile

// @m3_t4: a tiling of one tile: the tile loop runs once (0 to 3 step 4), and the row loop is 0 to min(4, 3)
func.func @m3_t4(%A: memref<3x6xf32> {llvm.noalias}, %B: memref<6x5xf32> {llvm.noalias}, %C: memref<3x5xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 3 step 4 {
    affine.for %i = affine_map<(d0) -> (0 + d0 * 1)>(%ii) to min affine_map<(d0) -> (4 + d0 * 1, 3)>(%ii) {
      affine.for %j = 0 to 5 {
        affine.for %k = 0 to 6 {
          %t0 = affine.load %C[%i, %j] : memref<3x5xf32>
          %t1 = affine.load %A[%i, %k] : memref<3x6xf32>
          %t2 = affine.load %B[%k, %j] : memref<6x5xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%i, %j] : memref<3x5xf32>
        }
      }
    }
  }
  func.return
}

// @m16_t1: tiles of one row: the row loop runs once per tile, at the tile loop's counter
func.func @m16_t1(%A: memref<16x6xf32> {llvm.noalias}, %B: memref<6x5xf32> {llvm.noalias}, %C: memref<16x5xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 16 {
    affine.for %i = affine_map<(d0) -> (0 + d0 * 1)>(%ii) to min affine_map<(d0) -> (1 + d0 * 1, 16)>(%ii) {
      affine.for %j = 0 to 5 {
        affine.for %k = 0 to 6 {
          %t0 = affine.load %C[%i, %j] : memref<16x5xf32>
          %t1 = affine.load %A[%i, %k] : memref<16x6xf32>
          %t2 = affine.load %B[%k, %j] : memref<6x5xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%i, %j] : memref<16x5xf32>
        }
      }
    }
  }
  func.return
}

// @runs_once: a loop over one value (t from 3 to 4) between the loops of I and J; the views have no closed form
func.func @runs_once(%A: memref<14x8xf32> {llvm.noalias}, %B: memref<8x10xf32> {llvm.noalias}, %C: memref<11x11xf32> {llvm.noalias}) {
  affine.for %i = 0 to 8 {
    affine.for %t = 3 to 4 {
      affine.for %j = 0 to 8 {
        affine.for %k = 0 to 8 {
          %t0 = affine.load %C[(%i + %t), (%j + %t)] : memref<11x11xf32>
          %t1 = affine.load %A[(%i + (2 * %t)), %k] : memref<14x8xf32>
          %t2 = affine.load %B[%k, ((%j - %t) + 5)] : memref<8x10xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[(%i + %t), (%j + %t)] : memref<11x11xf32>
        }
      }
    }
  }
  func.return
}

// @sv_skew_negative: A[i][6 - i - k]: an explicit view whose element stride along K is -1
func.func @sv_skew_negative(%A: memref<4x7xf32> {llvm.noalias}, %B: memref<4x4xf32> {llvm.noalias}, %C: memref<4x4xf32> {llvm.noalias}) {
  affine.for %i = 0 to 4 {
    affine.for %j = 0 to 4 {
      affine.for %k = 0 to 4 {
        %t0 = affine.load %C[%i, %j] : memref<4x4xf32>
        %t1 = affine.load %A[%i, ((6 - %i) - %k)] : memref<4x7xf32>
        %t2 = affine.load %B[%k, %j] : memref<4x4xf32>
        %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
        %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
        affine.store %t4, %C[%i, %j] : memref<4x4xf32>
      }
    }
  }
  func.return
}

// @sv_axa_rev_skew: A[i][i + 3 - k] * A[3 - k][3 - k + j]: both inputs explicit views that run downward along K
func.func @sv_axa_rev_skew(%A: memref<4x7xf32> {llvm.noalias}, %B: memref<?x7xf32> {llvm.noalias}, %C: memref<4x4xf32> {llvm.noalias}) {
  affine.for %i = 0 to 4 {
    affine.for %j = 0 to 4 {
      affine.for %k = 0 to 4 {
        %t0 = affine.load %C[%i, %j] : memref<4x4xf32>
        %t1 = affine.load %A[%i, ((%i + 3) - %k)] : memref<4x7xf32>
        %t2 = affine.load %A[(3 - %k), ((3 - %k) + %j)] : memref<4x7xf32>
        %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
        %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
        affine.store %t4, %C[%i, %j] : memref<4x4xf32>
      }
    }
  }
  func.return
}

// @m10_t4: three tiles: the tile loop runs three times, so it is a loop of the nest and the nest no band of three
func.func @m10_t4(%A: memref<10x6xf32> {llvm.noalias}, %B: memref<6x5xf32> {llvm.noalias}, %C: memref<10x5xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 10 step 4 {
    affine.for %i = affine_map<(d0) -> (0 + d0 * 1)>(%ii) to min affine_map<(d0) -> (4 + d0 * 1, 10)>(%ii) {
      affine.for %j = 0 to 5 {
        affine.for %k = 0 to 6 {
          %t0 = affine.load %C[%i, %j] : memref<10x5xf32>
          %t1 = affine.load %A[%i, %k] : memref<10x6xf32>
          %t2 = affine.load %B[%k, %j] : memref<6x5xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%i, %j] : memref<10x5xf32>
        }
      }
    }
  }
  func.return
}
