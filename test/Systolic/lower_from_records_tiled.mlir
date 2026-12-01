// --systolic-lower-from-records on tilings (Systolic/NestRecordChecks.h, RecordAtNest::splitAxes
// with `stepped`; Systolic/NestRecordLowering.h). The recognizer verifies the coordinates of a
// tiled nest over an order whose tile level has the tile as its stride and whose window level's
// bounds move with it; the record's refusals are then those of an axis of more than one level
// and a guard, whose text nothing reads, and its level_bounds give each window's bounds as the
// greatest and the least of affine forms of the tile level. The lowering reads the tile loop's
// step and the window's bounds from the nest, requires them to give the record's window at
// every tile, and evaluates the windows at every tile: each nonempty, each beginning where the one before ends. They then
// partition one range in increasing order, each value once, and the window's counter is the
// coordinate over it; a value left out, or one in two tiles, is refused. The same reading
// takes a digit of a coordinate over two loops that starts at 1 and steps by 2 (@split). The
// functions are as systolic-cfront translates test/SystolicCC/affine_tiled_min.c and
// affine_mapping.c, and two illegal tilings; Inputs/lower_from_records_tiled.json is what
// gemm-opt-mlir's `gemm-opt` says of this file (every pair of roots authorized, 64-bit index,
// four candidates a group). The records of @gap and @overlap are verified as those of the
// others are (their nests compute what they compute): only the lowering's own reading of the
// windows refuses them.
//
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/lower_from_records_tiled.json report=true" -o %t.mlir 2>&1 | FileCheck %s --check-prefix=REMARK
// REMARK: remark: GEMM 10x5x6 of nest 0 of m10_t4 lowered from its record as {{[0-9]+}} exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; I tiled: 3 tile(s) of loop 0 by 4, whose windows cover 0 to 10 once)
// REMARK: remark: GEMM 12x5x6 of nest 0 of exact lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; I tiled: 3 tile(s) of loop 0 by 4, whose windows cover 0 to 12 once)
// REMARK: remark: GEMM not lowered from its record: nest 0 of gap: the windows of loop 1 of the nest leave values out: the window at the tile 4 of loop 0 begins at 4, and the one before ends at 3
// REMARK: remark: GEMM not lowered from its record: nest 0 of overlap: the windows of loop 1 of the nest overlap: the window at the tile 4 of loop 0 begins at 4, and the one before ends at 5
// REMARK: remark: GEMM 7x5x11 of nest 0 of k_only_outer lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; K tiled: 3 tile(s) of loop 0 by 4, whose windows cover 0 to 11 once)
// REMARK: remark: GEMM 10x9x7 of nest 0 of mnk lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; I tiled: 3 tile(s) of loop 0 by 4, whose windows cover 0 to 10 once; J tiled: 3 tile(s) of loop 1 by 4, whose windows cover 0 to 9 once; K tiled: 3 tile(s) of loop 2 by 3, whose windows cover 0 to 7 once)
// REMARK: remark: GEMM 8x8x8 of nest 0 of split lowered from its record as 1 exact region(s) (formulas: {{.*}}; I counted over two loops)
//
// The tilings are one GEMM each; the illegal ones stay as they are. @split reads A's rows 1, 3,
// ..., 15 and C's rows 5, 9, ..., 33: y = 4 i0 + (i1 - 1) / 2.
// RUN: FileCheck %s --check-prefix=IR --input-file=%t.mlir
// IR-LABEL: func.func @m10_t4(
// IR-NOT:   affine.for
// IR:       systolic.matmul_tile
// IR-LABEL: func.func @exact(
// IR-NOT:   affine.for
// IR:       systolic.matmul_tile
// IR-LABEL: func.func @gap(
// IR:       affine.for %{{.*}} = 0 to 10 step 4 {
// IR-NOT:   systolic.matmul_tile
// IR-LABEL: func.func @overlap(
// IR:       affine.for %{{.*}} = 0 to 10 step 4 {
// IR-NOT:   systolic.matmul_tile
// IR-LABEL: func.func @k_only_outer(
// IR-NOT:   affine.for
// IR:       systolic.matmul_tile {{.*}} m = 7 n = 5 k = 11
// IR-LABEL: func.func @mnk(
// IR-NOT:   affine.for
// IR:       systolic.matmul_tile
// IR-LABEL: func.func @split(
// IR:       memref.subview %{{.*}}[1, 0] [8, 8] [2, 1]
// IR:       memref.subview %{{.*}}[5, 0] [8, 8] [4, 1]
// IR:       systolic.matmul_tile {{.*}} m = 8 n = 8 k = 8
//
// @exact's tiles divide 12, and the research proves the window [L0, L0 + 4): the record's
// bounds are affine, the nest's min(ii + 4, 12). The lowering takes them as one window because
// they give the same one at every tile the loop takes (0, 4 and 8).
// RUN: FileCheck %s --check-prefix=EXACT --input-file=%S/Inputs/lower_from_records_tiled.json
// EXACT:      "function":"exact"
// EXACT-SAME: "level_bounds":{"lower":{"constant":0,"levels":[{"coefficient":1,"level":0}]},"upper":{"constant":4,"levels":[{"coefficient":1,"level":0}]}}
//
// The records of @m10_t4 (line 2 of the file) edited. The tile level's stride must be the tile
// loop's step:
// RUN: sed '2s/"stride":4/"stride":2/' %S/Inputs/lower_from_records_tiled.json > %t.stride.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.stride.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=STRIDE
// STRIDE: remark: GEMM not lowered from its record: nest 0 of m10_t4: level 0 of the record has the stride 2, and loop 0 of the nest steps by 4
// The window's bounds must be the record's, form for form (here min(L0 + 5, 10) for the nest's
// min(ii + 4, 10)):
// RUN: sed '2s/"min":\[{"constant":4,/"min":[{"constant":5,/' %S/Inputs/lower_from_records_tiled.json > %t.window.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.window.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=WINDOW
// WINDOW: remark: GEMM not lowered from its record: nest 0 of m10_t4: level 1 of the record is not loop 1 of the nest: axis, direction or bounds differ
// Without the stride, nothing says what the guard is, and the gate refuses it:
// RUN: sed '2s/,"stride":4//' %S/Inputs/lower_from_records_tiled.json > %t.nostride.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.nostride.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NOSTRIDE
// NOSTRIDE: remark: GEMM not lowered from its record: nest 0 of m10_t4: the record's status is VERIFIED_NOT_MAPPED: the domain has a guard, so it is no box
//
// @diagonal: one tile loop bounds the windows of I and J, so the nest computes the blocks on
// C's diagonal only. The research reads the tile loop as a batch, which the gate refuses; with
// @m10_t4's record on @diagonal's binding (edit_nest_records.py transplant-NAME), every check
// of the record passes, and the lowering's reading of the nest refuses it.
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/lower_from_records_tiled.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=BATCH
// BATCH: remark: GEMM not lowered from its record: nest 0 of diagonal: the record's status is VERIFIED_NOT_MAPPED: the domain has a guard, so it is no box
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/lower_from_records_tiled.json transplant-diagonal %S/Inputs/lower_from_records_tiled.json m10_t4 > %t.diagonal.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.diagonal.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=DIAGONAL
// DIAGONAL: remark: GEMM not lowered from its record: nest 0 of diagonal: loop 0 of the nest bounds the windows of loops 1 and 2, and a tile loop bounds the window of one loop

// m10_t4: for (ii = 0; ii < 10; ii += 4) for (i = ii; i < MIN(ii + 4, 10); ++i): rows 0 to 9
func.func @m10_t4(%A: memref<10x6xf32> {llvm.noalias}, %B: memref<6x5xf32> {llvm.noalias}, %C: memref<10x5xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 10 step 4 {
    affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 4, 10)>(%ii) {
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

// exact: for (ii = 0; ii < 12; ii += 4) for (i = ii; i < MIN(ii + 4, 12); ++i): no partial tile
func.func @exact(%A: memref<12x6xf32> {llvm.noalias}, %B: memref<6x5xf32> {llvm.noalias}, %C: memref<12x5xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 12 step 4 {
    affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 4, 12)>(%ii) {
      affine.for %j = 0 to 5 {
        affine.for %k = 0 to 6 {
          %t0 = affine.load %C[%i, %j] : memref<12x5xf32>
          %t1 = affine.load %A[%i, %k] : memref<12x6xf32>
          %t2 = affine.load %B[%k, %j] : memref<6x5xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%i, %j] : memref<12x5xf32>
        }
      }
    }
  }
  func.return
}

// gap: the windows [ii, min(ii + 3, 10)) leave rows 3 and 7 out
func.func @gap(%A: memref<10x6xf32> {llvm.noalias}, %B: memref<6x5xf32> {llvm.noalias}, %C: memref<10x5xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 10 step 4 {
    affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 3, 10)>(%ii) {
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

// overlap: the windows [ii, min(ii + 5, 10)) put rows 4 and 8 in two tiles
func.func @overlap(%A: memref<10x6xf32> {llvm.noalias}, %B: memref<6x5xf32> {llvm.noalias}, %C: memref<10x5xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 10 step 4 {
    affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 5, 10)>(%ii) {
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

// k_only_outer: the tile loop of K outermost: for (kk = 0; kk < 11; kk += 4) ... for (k = kk; k < MIN(kk + 4, 11); ++k)
func.func @k_only_outer(%A: memref<7x11xf32> {llvm.noalias}, %B: memref<11x5xf32> {llvm.noalias}, %C: memref<7x5xf32> {llvm.noalias}) {
  affine.for %kk = 0 to 11 step 4 {
    affine.for %i = 0 to 7 {
      affine.for %j = 0 to 5 {
        affine.for %k = affine_map<(d0) -> (d0)>(%kk) to min affine_map<(d0) -> (d0 + 4, 11)>(%kk) {
          %t0 = affine.load %C[%i, %j] : memref<7x5xf32>
          %t1 = affine.load %A[%i, %k] : memref<7x11xf32>
          %t2 = affine.load %B[%k, %j] : memref<11x5xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%i, %j] : memref<7x5xf32>
        }
      }
    }
  }
  func.return
}

// mnk: I, J and K tiled by 4, 4 and 3, the three tile loops outside the three windows
func.func @mnk(%A: memref<10x7xf32> {llvm.noalias}, %B: memref<7x9xf32> {llvm.noalias}, %C: memref<10x9xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 10 step 4 {
    affine.for %jj = 0 to 9 step 4 {
      affine.for %kk = 0 to 7 step 3 {
        affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 4, 10)>(%ii) {
          affine.for %j = affine_map<(d0) -> (d0)>(%jj) to min affine_map<(d0) -> (d0 + 4, 9)>(%jj) {
            affine.for %k = affine_map<(d0) -> (d0)>(%kk) to min affine_map<(d0) -> (d0 + 3, 7)>(%kk) {
              %t0 = affine.load %C[%i, %j] : memref<10x9xf32>
              %t1 = affine.load %A[%i, %k] : memref<10x7xf32>
              %t2 = affine.load %B[%k, %j] : memref<7x9xf32>
              %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
              %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
              affine.store %t4, %C[%i, %j] : memref<10x9xf32>
            }
          }
        }
      }
    }
  }
  func.return
}

// split: I over two loops, the second from 1 by 2 (affine_mapping.c): A's row 8 i0 + i1, C's 16 i0 + 2 i1 + 3
func.func @split(%A: memref<16x8xf32> {llvm.noalias}, %B: memref<8x8xf32> {llvm.noalias}, %C: memref<34x8xf32> {llvm.noalias}) {
  affine.for %i0 = 0 to 2 {
    affine.for %j = 0 to 8 {
      affine.for %i1 = 1 to 8 step 2 {
        affine.for %k = 0 to 8 {
          %t0 = affine.load %C[16 * %i0 + 2 * %i1 + 3, %j] : memref<34x8xf32>
          %t1 = affine.load %A[8 * %i0 + %i1, %k] : memref<16x8xf32>
          %t2 = affine.load %B[%k, %j] : memref<8x8xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[16 * %i0 + 2 * %i1 + 3, %j] : memref<34x8xf32>
        }
      }
    }
  }
  func.return
}

// diagonal: one tile loop bounds the windows of I and J: only the blocks on C's diagonal
func.func @diagonal(%A: memref<10x6xf32> {llvm.noalias}, %B: memref<6x10xf32> {llvm.noalias}, %C: memref<10x10xf32> {llvm.noalias}) {
  affine.for %tt = 0 to 10 step 4 {
    affine.for %i = affine_map<(d0) -> (d0)>(%tt) to min affine_map<(d0) -> (d0 + 4, 10)>(%tt) {
      affine.for %j = affine_map<(d0) -> (d0)>(%tt) to min affine_map<(d0) -> (d0 + 4, 10)>(%tt) {
        affine.for %k = 0 to 6 {
          %t0 = affine.load %C[%i, %j] : memref<10x10xf32>
          %t1 = affine.load %A[%i, %k] : memref<10x6xf32>
          %t2 = affine.load %B[%k, %j] : memref<6x10xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%i, %j] : memref<10x10xf32>
        }
      }
    }
  }
  func.return
}
