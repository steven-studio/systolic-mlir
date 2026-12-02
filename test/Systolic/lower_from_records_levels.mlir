// --systolic-lower-from-records on nests whose record is not mapped only because an axis of
// I, J or K has more than one level (Systolic/NestRecordChecks.h, isSplitAxisRefusal;
// Systolic/NestRecordLowering.h). The fold, the coordinates and the views of such a record
// are verified at the symbolic tier. What each further level is is read from the nest: a loop
// whose counter no operation reads repeats the GEMM and is kept around the tiles; two loops
// of one axis that every index reads as (extent of the second) * first + second are the two
// digits of one coordinate. A coordinate all of whose loops repeat the GEMM, none read by an
// index, has one value: a loop that is not there, as for a record whose axis has no level
// (lower_from_records_unit.mlir). The functions are systolic-cfront's translations of
// test/SystolicCC/depth.c; Inputs/lower_from_records_levels.json is what gemm-opt-mlir's
// `gemm-opt` says of this file (every pair of roots authorized, 64-bit index, four candidates
// a group).
//
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/lower_from_records_levels.json report=true" -o %t.mlir 2>&1 | FileCheck %s --check-prefix=REMARK
// REMARK: remark: GEMM 8x8x16 of nest 0 of d4_splitk lowered from its record as {{[0-9]+}} exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; K counted over two loops)
// REMARK: remark: GEMM 8x8x8 of nest 0 of d5_tiled lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; I counted over two loops; J counted over two loops)
// REMARK: remark: GEMM 8x8x8 of nest 0 of d4_outer lowered from its record as 1 exact region(s) (formulas: {{.*}}; 1 loop(s) that repeat the GEMM kept around the tiles){{.*}}, repeated by 1 loop(s); the enclosing loops run it 2 time(s)
// REMARK: remark: GEMM 8x8x8 of nest 0 of d4_mid lowered from its record as 1 exact region(s) {{.*}}, repeated by 1 loop(s); the enclosing loops run it 3 time(s)
// A loop that repeats the GEMM inside a loop of K is not moved: each cell's sum would come in
// another order.
// REMARK: remark: GEMM not lowered from its record: nest 0 of d4_illegal: a loop that repeats the GEMM is inside a loop of K, and moving it out would change the order of each cell's sum
// A matrix-vector product under two loops that repeat it: the record puts I on one of them and
// J on the other, no index reads a loop of J, and J has one value.
// REMARK: remark: GEMM 8x1x8 of nest 0 of ng_matvec4 lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; J has one value and no loop; 2 loop(s) that repeat the GEMM kept around the tiles){{.*}}, repeated by 2 loop(s); the enclosing loops run it 4 time(s)
// Seven loops: two that repeat the GEMM (one outermost, one between the loops of J and I), I
// over two loops and K over two. The record's level of I is there the coordinate itself,
// 4 * i0 + i1, in a window that moves with the level of i0 (the record's level_bounds), and the
// record is of the candidate whose coordinates are verified, which the search finds fourth.
// REMARK: remark: GEMM 8x8x16 of nest 0 of d7 lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; I counted over two loops; K counted over two loops; 2 loop(s) that repeat the GEMM kept around the tiles){{.*}}, repeated by 2 loop(s); the enclosing loops run it 6 time(s)
//
// RUN: FileCheck %s --check-prefix=IR --input-file=%t.mlir
// IR-LABEL: func.func @d4_splitk(
// IR-NOT:   affine.for
// IR:       systolic.matmul_tile {{.*}} m = 8 n = 8 k = 16
// IR-LABEL: func.func @d4_outer(
// IR:       affine.for %{{.*}} = 0 to 2 {
// IR:         systolic.matmul_tile
// IR-LABEL: func.func @d4_mid(
// IR:       affine.for %{{.*}} = 0 to 3 {
// IR:         systolic.matmul_tile
// IR-LABEL: func.func @d4_illegal(
// IR-NOT:   systolic.matmul_tile
// IR-LABEL: func.func @ng_matvec4(
// IR:       affine.for %{{.*}} = 0 to 2 {
// IR-NEXT:    affine.for %{{.*}} = 0 to 2 {
// IR-NOT:   affine.for
// IR:           memref.reinterpret_cast %{{.*}} to offset: [0], sizes: [8, 1], strides: [1, 1] : memref<8xf32>
// IR:           systolic.matmul_tile {{.*}} n = 1 k = 8
// IR-LABEL: func.func @d7(
// IR:       affine.for %{{.*}} = 0 to 2 {
// IR-NEXT:    affine.for %{{.*}} = 0 to 3 {
// IR:           systolic.matmul_tile {{.*}} m = 8 n = 8 k = 16
//
// The two loops of a coordinate must be read in proportion, by the nest and by the record
// alike. Here the record's view of A is changed to 4 * level2 + level3 (K's first loop read 4
// times as much as the second, whose extent is 8): that is no coordinate over the two loops,
// the record has no form to compare with the nest's, and the nest is left as it is.
// RUN: sed 's/{"coefficient":8,"level":2}/{"coefficient":4,"level":2}/' %S/Inputs/lower_from_records_levels.json > %t.tampered.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.tampered.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=TAMPERED
// TAMPERED: remark: GEMM not lowered from its record: nest 0 of d4_splitk: the record has no affine closed form for dimension 1 of the view of A

// @d4_splitk: K = 8 k0 + k1 over two loops
func.func @d4_splitk(%A: memref<8x16xf32> {llvm.noalias}, %B: memref<16x8xf32> {llvm.noalias}, %C: memref<8x8xf32> {llvm.noalias}) {
  affine.for %i = 0 to 8 {
    affine.for %j = 0 to 8 {
      affine.for %k0 = 0 to 2 {
        affine.for %k1 = 0 to 8 {
          %t0 = affine.load %C[%i, %j] : memref<8x8xf32>
          %t1 = affine.load %A[%i, ((8 * %k0) + %k1)] : memref<8x16xf32>
          %t2 = affine.load %B[((8 * %k0) + %k1), %j] : memref<16x8xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%i, %j] : memref<8x8xf32>
        }
      }
    }
  }
  func.return
}

// @d5_tiled: I = 4 i0 + i1 and J = 4 j0 + j1, the tile loops outside
func.func @d5_tiled(%A: memref<8x8xf32> {llvm.noalias}, %B: memref<8x8xf32> {llvm.noalias}, %C: memref<8x8xf32> {llvm.noalias}) {
  affine.for %i0 = 0 to 2 {
    affine.for %j0 = 0 to 2 {
      affine.for %i1 = 0 to 4 {
        affine.for %j1 = 0 to 4 {
          affine.for %k = 0 to 8 {
            %t0 = affine.load %C[((4 * %i0) + %i1), ((4 * %j0) + %j1)] : memref<8x8xf32>
            %t1 = affine.load %A[((4 * %i0) + %i1), %k] : memref<8x8xf32>
            %t2 = affine.load %B[%k, ((4 * %j0) + %j1)] : memref<8x8xf32>
            %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
            %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
            affine.store %t4, %C[((4 * %i0) + %i1), ((4 * %j0) + %j1)] : memref<8x8xf32>
          }
        }
      }
    }
  }
  func.return
}

// @d4_outer: a loop r around the GEMM: no index reads it, it repeats the GEMM twice
func.func @d4_outer(%A: memref<8x8xf32> {llvm.noalias}, %B: memref<8x8xf32> {llvm.noalias}, %C: memref<8x8xf32> {llvm.noalias}) {
  affine.for %r = 0 to 2 {
    affine.for %i = 0 to 8 {
      affine.for %j = 0 to 8 {
        affine.for %k = 0 to 8 {
          %t0 = affine.load %C[%i, %j] : memref<8x8xf32>
          %t1 = affine.load %A[%i, %k] : memref<8x8xf32>
          %t2 = affine.load %B[%k, %j] : memref<8x8xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%i, %j] : memref<8x8xf32>
        }
      }
    }
  }
  func.return
}

// @d4_mid: the repeating loop between the loops of J and K
func.func @d4_mid(%A: memref<8x8xf32> {llvm.noalias}, %B: memref<8x8xf32> {llvm.noalias}, %C: memref<8x8xf32> {llvm.noalias}) {
  affine.for %i = 0 to 8 {
    affine.for %j = 0 to 8 {
      affine.for %r = 0 to 3 {
        affine.for %k = 0 to 8 {
          %t0 = affine.load %C[%i, %j] : memref<8x8xf32>
          %t1 = affine.load %A[%i, %k] : memref<8x8xf32>
          %t2 = affine.load %B[%k, %j] : memref<8x8xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%i, %j] : memref<8x8xf32>
        }
      }
    }
  }
  func.return
}

// @d4_illegal: the repeating loop inside the loop of K
func.func @d4_illegal(%A: memref<8x8xf32> {llvm.noalias}, %B: memref<8x8xf32> {llvm.noalias}, %C: memref<8x8xf32> {llvm.noalias}) {
  affine.for %i = 0 to 8 {
    affine.for %j = 0 to 8 {
      affine.for %k = 0 to 8 {
        affine.for %r = 0 to 2 {
          %t0 = affine.load %C[%i, %j] : memref<8x8xf32>
          %t1 = affine.load %A[%i, %k] : memref<8x8xf32>
          %t2 = affine.load %B[%k, %j] : memref<8x8xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %C[%i, %j] : memref<8x8xf32>
        }
      }
    }
  }
  func.return
}

// @ng_matvec4: y[i] += M[i][j] * x[j] repeated: the record puts J on a loop that repeats, and no index reads a loop of J:
// J has one value
func.func @ng_matvec4(%M: memref<8x8xf32> {llvm.noalias}, %x: memref<8xf32> {llvm.noalias}, %y: memref<8xf32> {llvm.noalias}) {
  affine.for %r = 0 to 2 {
    affine.for %s = 0 to 2 {
      affine.for %i = 0 to 8 {
        affine.for %j = 0 to 8 {
          %t0 = affine.load %y[%i] : memref<8xf32>
          %t1 = affine.load %M[%i, %j] : memref<8x8xf32>
          %t2 = affine.load %x[%j] : memref<8xf32>
          %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
          %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
          affine.store %t4, %y[%i] : memref<8xf32>
        }
      }
    }
  }
  func.return
}
// @d7: r0, i0, j, r1, i1, k0, k1: the loops r0 and r1 repeat the GEMM
func.func @d7(%A: memref<8x16xf32> {llvm.noalias}, %B: memref<16x8xf32> {llvm.noalias}, %C: memref<8x8xf32> {llvm.noalias}) {
  affine.for %r0 = 0 to 2 {
    affine.for %i0 = 0 to 2 {
      affine.for %j = 0 to 8 {
        affine.for %r1 = 0 to 3 {
          affine.for %i1 = 0 to 4 {
            affine.for %k0 = 0 to 2 {
              affine.for %k1 = 0 to 8 {
                %t0 = affine.load %C[((4 * %i0) + %i1), %j] : memref<8x8xf32>
                %t1 = affine.load %A[((4 * %i0) + %i1), ((8 * %k0) + %k1)] : memref<8x16xf32>
                %t2 = affine.load %B[((8 * %k0) + %k1), %j] : memref<16x8xf32>
                %t3 = arith.mulf %t1, %t2 fastmath<reassoc> : f32
                %t4 = arith.addf %t0, %t3 fastmath<reassoc> : f32
                affine.store %t4, %C[((4 * %i0) + %i1), %j] : memref<8x8xf32>
              }
            }
          }
        }
      }
    }
  }
  func.return
}
