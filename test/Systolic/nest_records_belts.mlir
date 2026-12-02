// The lowering's checks of a record against the shape of the nest in front of it
// (Systolic/NestRecordLowering.h), each reached by a record that passes every check on the
// record itself. Seven nests that are no plain box of three loops counted as written:
// batches, an assignment, a GEMM with K = 1 over two loops, a loop of step 2, a coordinate
// written I = i + 1 or I = 2 i, a run-time offset.
//
// The records as the recognizer wrote them (Inputs/nest_records_belts.json): three are lowered,
// each as what its record says it is (the batches kept as a batch loop, the two coordinates
// that are no loop's counter by the record's closed forms of the views), and four are left
// because their record does not verify a GEMM.
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records_belts.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=HONEST
// HONEST: remark: GEMM 16x8x12 of nest 0 of batched lowered from its record as 5 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic){{.*}}batched: 2 batch iteration(s) of 1 batch loop(s)
// HONEST: remark: GEMM not lowered from its record: nest 0 of assigned: the record's status is NO_GEMM
// HONEST: remark: GEMM not lowered from its record: nest 0 of twoloops: the record's status is VERIFIED_NOT_MAPPED
// HONEST: remark: GEMM not lowered from its record: nest 0 of stepped: the record's status is VERIFIED_NOT_MAPPED
// HONEST: remark: GEMM 16x8x12 of nest 0 of offset lowered from its record as 5 exact region(s) (formulas:
// HONEST: remark: GEMM 16x8x12 of nest 0 of doubled lowered from its record as 5 exact region(s) (formulas:
// HONEST: remark: GEMM not lowered from its record: nest 0 of symbolic: the record's status is NOT_VERIFIED
// HONEST-NOT: remark:
//
// Each nest's own record with @single's verified content in it (Inputs/edit_nest_records.py,
// transplant-NAME): the nest's binding and its function's roots, so every check on the record
// passes, and the record now says of the nest what is true of another: a box of three loops
// counted as written. The lowering compares it with the nest itself and refuses, in its own
// words; a record cannot make a nest what it is not.
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records_belts.json transplant-batched > %t.batched.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.batched.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=BATCHED
// BATCHED: remark: GEMM not lowered from its record: nest 0 of batched: the nest has more than three loops, and the record's GEMM is a box of three
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records_belts.json transplant-assigned > %t.assigned.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.assigned.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=ASSIGNED
// ASSIGNED: remark: GEMM not lowered from its record: nest 0 of assigned: the nest has 2 loops, and the record's GEMM is a box of three
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records_belts.json transplant-twoloops > %t.twoloops.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.twoloops.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=TWOLOOPS
// TWOLOOPS: remark: GEMM not lowered from its record: nest 0 of twoloops: the nest has 2 loops, and the record's GEMM is a box of three
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records_belts.json transplant-stepped > %t.stepped.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.stepped.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=STEPPED
// STEPPED: remark: GEMM not lowered from its record: nest 0 of stepped: a loop of the nest has no constant bounds, a step other than 1, or results
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records_belts.json transplant-offset > %t.offset.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.offset.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=OFFSET
// OFFSET: remark: GEMM not lowered from its record: nest 0 of offset: dimension 0 of the record's view of A is not the nest's index: 1 * loop 0 + 1
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records_belts.json transplant-doubled > %t.doubled.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.doubled.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=DOUBLED
// DOUBLED: remark: GEMM not lowered from its record: nest 0 of doubled: dimension 0 of the record's view of A is not the nest's index: 2 * loop 0 + 0
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records_belts.json transplant-symbolic > %t.symbolic.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.symbolic.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=SYMBOLIC
// SYMBOLIC: remark: GEMM not lowered from its record: nest 0 of symbolic: the nest reads A at an index the lowering cannot read as an affine form of its loops
// With every transplanted record, no tile is made of the nest it was put on.
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.symbolic.json" | FileCheck %s --check-prefix=NOTILE
// NOTILE-LABEL: func.func @symbolic
// NOTILE-NOT: systolic.matmul_tile
// NOTILE: return
// Two batches of C += A B.
func.func @batched(%a: memref<2x16x12xf32>, %b: memref<2x12x8xf32>, %c: memref<2x16x8xf32> {llvm.noalias}) {
  affine.for %p = 0 to 2 {
    affine.for %i = 0 to 16 {
      affine.for %j = 0 to 8 {
        affine.for %k = 0 to 12 {
          %z = affine.load %c[%p, %i, %j] : memref<2x16x8xf32>
          %x = affine.load %a[%p, %i, %k] : memref<2x16x12xf32>
          %y = affine.load %b[%p, %k, %j] : memref<2x12x8xf32>
          %m = arith.mulf %x, %y : f32
          %s = arith.addf %z, %m fastmath<reassoc> : f32
          affine.store %s, %c[%p, %i, %j] : memref<2x16x8xf32>
        }
      }
    }
  }
  return
}
// C = A B over two loops (K = 1), each element of C written once.
func.func @assigned(%a: memref<16x12xf32>, %b: memref<12x8xf32>, %c: memref<16x8xf32> {llvm.noalias}) {
  affine.for %i = 0 to 16 {
    affine.for %j = 0 to 8 {
      %x = affine.load %a[%i, 0] : memref<16x12xf32>
      %y = affine.load %b[0, %j] : memref<12x8xf32>
      %m = arith.mulf %x, %y fastmath<reassoc> : f32
      affine.store %m, %c[%i, %j] : memref<16x8xf32>
    }
  }
  return
}
// C += A B with K = 1, over two loops.
func.func @twoloops(%a: memref<16x12xf32>, %b: memref<12x8xf32>, %c: memref<16x8xf32> {llvm.noalias}) {
  affine.for %i = 0 to 16 {
    affine.for %j = 0 to 8 {
      %z = affine.load %c[%i, %j] : memref<16x8xf32>
      %x = affine.load %a[%i, 0] : memref<16x12xf32>
      %y = affine.load %b[0, %j] : memref<12x8xf32>
      %m = arith.mulf %x, %y : f32
      %s = arith.addf %z, %m fastmath<reassoc> : f32
      affine.store %s, %c[%i, %j] : memref<16x8xf32>
    }
  }
  return
}
// The rows of C every second one: a loop of step 2.
func.func @stepped(%a: memref<32x12xf32>, %b: memref<12x8xf32>, %c: memref<32x8xf32> {llvm.noalias}) {
  affine.for %i = 0 to 32 step 2 {
    affine.for %j = 0 to 8 {
      affine.for %k = 0 to 12 {
        %z = affine.load %c[%i, %j] : memref<32x8xf32>
        %x = affine.load %a[%i, %k] : memref<32x12xf32>
        %y = affine.load %b[%k, %j] : memref<12x8xf32>
        %m = arith.mulf %x, %y : f32
        %s = arith.addf %z, %m fastmath<reassoc> : f32
        affine.store %s, %c[%i, %j] : memref<32x8xf32>
      }
    }
  }
  return
}
// C[i + 1][j] += A[i + 1][k] B[k][j]: the lowering's coordinate is I = i + 1.
func.func @offset(%a: memref<17x12xf32>, %b: memref<12x8xf32>, %c: memref<17x8xf32> {llvm.noalias}) {
  affine.for %i = 0 to 16 {
    affine.for %j = 0 to 8 {
      affine.for %k = 0 to 12 {
        %z = affine.load %c[%i + 1, %j] : memref<17x8xf32>
        %x = affine.load %a[%i + 1, %k] : memref<17x12xf32>
        %y = affine.load %b[%k, %j] : memref<12x8xf32>
        %m = arith.mulf %x, %y : f32
        %s = arith.addf %z, %m fastmath<reassoc> : f32
        affine.store %s, %c[%i + 1, %j] : memref<17x8xf32>
      }
    }
  }
  return
}
// C[2 i][j] += A[2 i][k] B[k][j]: the lowering's coordinate is I = 2 i.
func.func @doubled(%a: memref<32x12xf32>, %b: memref<12x8xf32>, %c: memref<32x8xf32> {llvm.noalias}) {
  affine.for %i = 0 to 16 {
    affine.for %j = 0 to 8 {
      affine.for %k = 0 to 12 {
        %z = affine.load %c[%i * 2, %j] : memref<32x8xf32>
        %x = affine.load %a[%i * 2, %k] : memref<32x12xf32>
        %y = affine.load %b[%k, %j] : memref<12x8xf32>
        %m = arith.mulf %x, %y : f32
        %s = arith.addf %z, %m fastmath<reassoc> : f32
        affine.store %s, %c[%i * 2, %j] : memref<32x8xf32>
      }
    }
  }
  return
}
// A read at a run-time offset: A[i + s][k].
func.func @symbolic(%a: memref<32x12xf32>, %b: memref<12x8xf32>, %c: memref<16x8xf32> {llvm.noalias}, %s0: index) {
  affine.for %i = 0 to 16 {
    affine.for %j = 0 to 8 {
      affine.for %k = 0 to 12 {
        %z = affine.load %c[%i, %j] : memref<16x8xf32>
        %x = affine.load %a[%i + symbol(%s0), %k] : memref<32x12xf32>
        %y = affine.load %b[%k, %j] : memref<12x8xf32>
        %m = arith.mulf %x, %y : f32
        %s = arith.addf %z, %m fastmath<reassoc> : f32
        affine.store %s, %c[%i, %j] : memref<16x8xf32>
      }
    }
  }
  return
}
