// A GEMM whose extents are values of the run (for i = 0 to %M, over memref<?x?xf32>), lowered
// from the record gemm-opt writes of it (Systolic/DynamicExtentLowering.h). gemm-opt's
// checkers verify the nest over a scope, a range of each argument and of each open extent;
// its record proves besides, at every value of the index width, under which runtime guard
// every access is inside its root (gemm.dynamic_bounds). The second layer compares each
// level's upper bound with the very SSA value the nest's loop runs to, and emits tiles under
// a run-time test of that guard alone: no range bounds a size, and the scope is named in the
// remark as what the checkers verified. The nest's own loops run over what the tiles leave,
// and the nest as written where the test fails.
//
// The records are written here, by the gemm-opt the build names; every refused record below
// is that file with one field edited (the edit is checked to have been made).
// REQUIRES: gemm-opt
//
// RUN: %gemm-opt %s --index-bit-width=64 "--authorize=roots 0 and 1 are separate,roots 0 and 2 are separate,roots 1 and 2 are separate" --max-level=1 --candidates-per-group=1 --timeout-ms=30000 --max-points=1024 "--scope=3:1:2,4:1:2,5:1:2,dim(0.0):1:2,dim(0.1):1:2,dim(1.0):1:2,dim(1.1):1:2,dim(2.0):1:2,dim(2.1):1:2" -o %t.json
//
// Lowered: M, N and K at least 1, the record's six conjuncts, and the six comparisons the
// lowering makes of its own.
// RUN: systolic-opt %s --systolic-lower-from-records="nest-records=%t.json report=true" -o %t.mlir 2>&1 | FileCheck %s --check-prefix=REMARK
// REMARK: remark: GEMM of nest 0 of dyn with symbolic extents (M argument 3 of the function, verified in [1, 2], N argument 4 of the function, verified in [1, 2], K argument 5 of the function, verified in [1, 2]) lowered from its record as tiles of 4x4x4, 1 exact region(s) each, under a run-time guard of 15 conjunct(s); the nest itself runs over what the tiles leave, and as written where the guard fails
// REMARK: remark: GEMM of nest 0 of dyn_affine with symbolic extents (M argument 3 of the function, verified in [1, 2], N argument 4 of the function, verified in [1, 2], K argument 5 of the function, verified in [1, 2]) lowered from its record as tiles of 4x4x4, 1 exact region(s) each, under a run-time guard of 15 conjunct(s)
//
// RUN: FileCheck %s --check-prefix=IR --input-file=%t.mlir
// RUN: FileCheck %s --check-prefix=UNBOUNDED --input-file=%t.mlir
// UNBOUNDED-NOT: arith.cmpi sle
// UNBOUNDED-NOT: arith.cmpi slt
// UNBOUNDED-NOT: arith.cmpi ule
// UNBOUNDED-NOT: arith.cmpi ult
// IR-LABEL: func.func @dyn(
// IR-SAME:    %[[A:[^:]*]]: memref<?x?xf32> {llvm.noalias}, %[[B:[^:]*]]: memref<?x?xf32> {llvm.noalias}, %[[C:[^:]*]]: memref<?x?xf32> {llvm.noalias}, %[[M:[^:]*]]: index, %[[N:[^:]*]]: index, %[[K:[^:]*]]: index)
// Each extent of the run at least 1, as a signed value; nothing bounds one from above.
// IR:         arith.cmpi sge, %[[M]], %c1
// IR:         arith.cmpi sge, %[[N]], %c1
// IR:         arith.cmpi sge, %[[K]], %c1
// The full tiles of each extent.
// IR:         %[[T:.*]] = arith.constant 4 : index
// IR:         %[[MR:.*]] = arith.remsi %[[M]], %[[T]]
// IR:         %[[MF:.*]] = arith.subi %[[M]], %[[MR]]
// IR:         %[[NR:.*]] = arith.remsi %[[N]], %[[T]]
// IR:         %[[NF:.*]] = arith.subi %[[N]], %[[NR]]
// IR:         %[[KR:.*]] = arith.remsi %[[K]], %[[T]]
// IR:         %[[KF:.*]] = arith.subi %[[K]], %[[KR]]
// The lowering's own six comparisons: every extent a view reads holds its loop.
// IR:         %[[A0:.*]] = memref.dim %[[A]], %
// IR:         arith.cmpi uge, %[[A0]], %[[M]]
// IR:         %[[A1:.*]] = memref.dim %[[A]], %
// IR:         arith.cmpi uge, %[[A1]], %[[K]]
// IR:         %[[B0:.*]] = memref.dim %[[B]], %
// IR:         arith.cmpi uge, %[[B0]], %[[K]]
// IR:         %[[B1:.*]] = memref.dim %[[B]], %
// IR:         arith.cmpi uge, %[[B1]], %[[N]]
// IR:         %[[C0:.*]] = memref.dim %[[C]], %
// IR:         arith.cmpi uge, %[[C0]], %[[M]]
// IR:         %[[C1:.*]] = memref.dim %[[C]], %
// IR:         %[[LAST:.*]] = arith.cmpi uge, %[[C1]], %[[N]]
// IR:         %[[OK:.*]] = arith.andi %{{.*}}, %[[LAST]]
// IR:         scf.if %[[OK]] {
// The tiles: windows of 4 x 4 at the tile loops' counters.
// IR:           scf.for %[[IT:.*]] = %[[Z:.*]] to %[[MF]] step %[[T]] {
// IR:             scf.for %[[JT:.*]] = %[[Z]] to %[[NF]] step %[[T]] {
// IR:               scf.for %[[KT:.*]] = %[[Z]] to %[[KF]] step %[[T]] {
// IR:                 memref.subview %[[A]][%[[IT]], %[[KT]]] [4, 4] [1, 1]
// IR:                 memref.subview %[[B]][%[[KT]], %[[JT]]] [4, 4] [1, 1]
// IR:                 %[[CV:.*]] = memref.subview %[[C]][%[[IT]], %[[JT]]] [4, 4] [1, 1]
// IR:                 %[[R:.*]] = systolic.matmul_tile {{.*}} m = 4 n = 4 k = 4
// IR:                 bufferization.materialize_in_destination %[[R]] in restrict writable %[[CV]]
// The nest again: the rest of K for the cells of the tiles, the rest of N for their rows,
// the rest of M.
// IR:           scf.for %{{.*}} = %[[Z]] to %[[MF]] step %
// IR-NEXT:        scf.for %{{.*}} = %[[Z]] to %[[NF]] step %
// IR-NEXT:          scf.for %{{.*}} = %[[KF]] to %[[K]] step %
// IR:                 arith.mulf {{.*}} fastmath<reassoc>
// IR:           scf.for %{{.*}} = %[[Z]] to %[[MF]] step %
// IR-NEXT:        scf.for %{{.*}} = %[[NF]] to %[[N]] step %
// IR-NEXT:          scf.for %{{.*}} = %[[Z]] to %[[K]] step %
// IR:           scf.for %{{.*}} = %[[MF]] to %[[M]] step %
// IR-NEXT:        scf.for %{{.*}} = %[[Z]] to %[[N]] step %
// IR-NEXT:          scf.for %{{.*}} = %[[Z]] to %[[K]] step %
// Elsewhere: the nest as written.
// IR:         } else {
// IR-NEXT:      scf.for %{{.*}} = %c0 to %[[M]] step %c1 {
// IR-NEXT:        scf.for %{{.*}} = %c0 to %[[N]] step %c1 {
// IR-NEXT:          scf.for %{{.*}} = %c0 to %[[K]] step %c1 {
// IR-NOT:       systolic.matmul_tile
// IR:         return
// affine.for: the copies' bounds are symbols computed before the test.
// IR-LABEL: func.func @dyn_affine(
// IR-SAME:    {llvm.noalias}, %[[AM:[^:]*]]: index, %[[AN:[^:]*]]: index, %[[AK:[^:]*]]: index)
// IR:         %[[AMF:.*]] = arith.subi %[[AM]], %
// IR:         %[[ANF:.*]] = arith.subi %[[AN]], %
// IR:         %[[AKF:.*]] = arith.subi %[[AK]], %
// IR:         scf.if
// IR:                 systolic.matmul_tile {{.*}} m = 4 n = 4 k = 4
// IR:           affine.for %{{.*}} = %[[AZ:.*]] to %[[AMF]] {
// IR-NEXT:        affine.for %{{.*}} = %[[AZ]] to %[[ANF]] {
// IR-NEXT:          affine.for %{{.*}} = %[[AKF]] to %[[AK]] {
// IR:           affine.for %{{.*}} = %[[AZ]] to %[[AMF]] {
// IR-NEXT:        affine.for %{{.*}} = %[[ANF]] to %[[AN]] {
// IR-NEXT:          affine.for %{{.*}} = %[[AZ]] to %[[AK]] {
// IR:           affine.for %{{.*}} = %[[AMF]] to %[[AM]] {
// IR-NEXT:        affine.for %{{.*}} = %[[AZ]] to %[[AN]] {
// IR-NEXT:          affine.for %{{.*}} = %[[AZ]] to %[[AK]] {
// IR:         } else {
// IR-NEXT:      affine.for %{{.*}} = 0 to %[[AM]] {
// IR-NEXT:        affine.for %{{.*}} = 0 to %[[AN]] {
// IR-NEXT:          affine.for %{{.*}} = 0 to %[[AK]] {
//
// On the fleet, with tiles of 2: the tile's plan, once, inside the tile loops; and the
// output goes on through the FPGA lowering and to the LLVM dialect.
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.json dynamic-tile=2" -o %t.fleet.mlir
// RUN: FileCheck %s --check-prefix=FLEET --input-file=%t.fleet.mlir
// FLEET-LABEL: func.func @dyn(
// FLEET:         memref.subview %{{.*}}[%{{.*}}, %{{.*}}] [2, 2] [1, 1]
// FLEET:         systolic.matmul_tile {{.*}} m = 2 n = 2 k = 2 on @acc_{{.*}} {systolic.gemm = 0 : i64
// FLEET-LABEL: func.func @dyn_affine(
// FLEET:         systolic.matmul_tile {{.*}} m = 2 n = 2 k = 2 on @acc_{{.*}} {systolic.gemm = 1 : i64
// RUN: systolic-opt %t.fleet.mlir --lower-systolic-matmul-tile-to-fpga | systolic-opt --systolic-runtime-to-llvm -o /dev/null
// RUN: not systolic-opt %s --systolic-lower-from-records="nest-records=%t.json dynamic-tile=0" -o /dev/null 2>&1 | FileCheck %s --check-prefix=TILE0
// TILE0: systolic-lower-from-records: dynamic-tile is the side of a tile, at least 1
//
// The record names another argument than the one the nest's loop runs to: refused.
// RUN: sed 's/"upper_form":{"constant":0,"parameters":\[{"argument":3,/"upper_form":{"constant":0,"parameters":[{"argument":4,/' %t.json > %t.other-argument.json
// RUN: not cmp -s %t.json %t.other-argument.json
// RUN: systolic-opt %s --systolic-lower-from-records="nest-records=%t.other-argument.json report=true" -o %t.other-argument.mlir 2>&1 | FileCheck %s --check-prefix=OTHER-ARGUMENT
// OTHER-ARGUMENT: remark: GEMM not lowered from its record: nest 0 of dyn: level 0 of the record runs to argument 4 of the function, and loop 0 of the nest to argument 3 of the function
// OTHER-ARGUMENT: remark: GEMM not lowered from its record: nest 0 of dyn_affine: level 0 of the record runs to argument 4 of the function, and loop 0 of the nest to argument 3 of the function
// RUN: FileCheck %s --check-prefix=LEFT --input-file=%t.other-argument.mlir
// LEFT-NOT: systolic.matmul_tile
// LEFT-NOT: scf.if
//
// The record names an extent of a root where the nest's loop runs to an argument: refused.
// RUN: sed 's/{"argument":3,"coefficient":1,"parameter":0,"scope":\[1,2\],"source":"argument"}/{"root":0,"dimension":0,"coefficient":1,"parameter":0,"scope":[1,2],"source":"extent"}/' %t.json > %t.extent.json
// RUN: not cmp -s %t.json %t.extent.json
// RUN: systolic-opt %s --systolic-lower-from-records="nest-records=%t.extent.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=EXTENT
// EXTENT: remark: GEMM not lowered from its record: nest 0 of dyn: level 0 of the record runs to extent 0 of root 0, and loop 0 of the nest to argument 3 of the function
//
// The record no longer proves that every access is inside its root: refused by the gate.
// RUN: sed 's/"status":"PROVEN","tier":"SYMBOLIC"},"runtime_guard"/"status":"UNKNOWN","tier":"PROPOSED"},"runtime_guard"/' %t.json > %t.noclaim.json
// RUN: not cmp -s %t.json %t.noclaim.json
// RUN: systolic-opt %s --systolic-lower-from-records="nest-records=%t.noclaim.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NOCLAIM
// NOCLAIM: remark: GEMM not lowered from its record: nest 0 of dyn: the record's extents are symbols, and it does not prove that every access of the nest is inside its root (gemm.dynamic_bounds.in_bounds)
//
// The record's scope taken away: the checkers' claims would be of every value, which nothing
// verified. The scope bounds no run, and a record must still say what was verified.
// RUN: sed 's/"scope":\[{"argument":3[^]]*\]/"scope":[]/' %t.json > %t.noscope.json
// RUN: not cmp -s %t.json %t.noscope.json
// RUN: systolic-opt %s --systolic-lower-from-records="nest-records=%t.noscope.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NOSCOPE
// NOSCOPE: remark: GEMM not lowered from its record: nest 0 of dyn: level 0 of the record runs to argument 3 of the function, which has no range in the record's scope
//
// A conjunct of the record's guard taken away (that A has K columns). gemm-opt's systolic
// target refuses such a contract (the first layer; gemm-opt-mlir's dynamic_bounds.test). Here
// the tiles still run inside their roots: the lowering's own six comparisons are emitted
// whatever the record's guard says, and one conjunct fewer is counted.
// RUN: sed 's/{"constant":0,"dimension":1,"kind":"extent_at_least","parameters":\[{"argument":5,"coefficient":1,"source":"argument"}\],"root":0,"text":"extent 1 of root 0 >= argument 5"},//' %t.json > %t.noguard.json
// RUN: not cmp -s %t.json %t.noguard.json
// RUN: systolic-opt %s --systolic-lower-from-records="nest-records=%t.noguard.json report=true" -o %t.noguard.mlir 2>&1 | FileCheck %s --check-prefix=NOGUARD
// NOGUARD: remark: GEMM of nest 0 of dyn with symbolic extents {{.*}} under a run-time guard of 14 conjunct(s)
// RUN: FileCheck %s --check-prefix=NOGUARD-IR --input-file=%t.noguard.mlir
// NOGUARD-IR-LABEL: func.func @dyn(
// NOGUARD-IR-SAME:    %[[A:[^:]*]]: memref<?x?xf32> {llvm.noalias}, %{{.*}}: memref<?x?xf32> {llvm.noalias}, %{{.*}}: memref<?x?xf32> {llvm.noalias}, %{{.*}}: index, %{{.*}}: index, %[[K:[^:]*]]: index)
// NOGUARD-IR:         arith.remsi
// NOGUARD-IR:         %[[A1:.*]] = memref.dim %[[A]], %c1
// NOGUARD-IR:         arith.cmpi uge, %[[A1]], %[[K]]
// NOGUARD-IR:         scf.if

func.func @dyn(%A: memref<?x?xf32> {llvm.noalias}, %B: memref<?x?xf32> {llvm.noalias},
               %C: memref<?x?xf32> {llvm.noalias}, %M: index, %N: index, %K: index) {
  %c0 = arith.constant 0 : index
  %c1 = arith.constant 1 : index
  scf.for %i = %c0 to %M step %c1 {
    scf.for %j = %c0 to %N step %c1 {
      scf.for %k = %c0 to %K step %c1 {
        %c = memref.load %C[%i, %j] : memref<?x?xf32>
        %a = memref.load %A[%i, %k] : memref<?x?xf32>
        %b = memref.load %B[%k, %j] : memref<?x?xf32>
        %p = arith.mulf %a, %b fastmath<reassoc> : f32
        %s = arith.addf %c, %p fastmath<reassoc> : f32
        memref.store %s, %C[%i, %j] : memref<?x?xf32>
      }
    }
  }
  return
}

func.func @dyn_affine(%A: memref<?x?xf32> {llvm.noalias}, %B: memref<?x?xf32> {llvm.noalias},
                      %C: memref<?x?xf32> {llvm.noalias}, %M: index, %N: index, %K: index) {
  affine.for %i = 0 to %M {
    affine.for %j = 0 to %N {
      affine.for %k = 0 to %K {
        %c = affine.load %C[%i, %j] : memref<?x?xf32>
        %a = affine.load %A[%i, %k] : memref<?x?xf32>
        %b = affine.load %B[%k, %j] : memref<?x?xf32>
        %p = arith.mulf %a, %b fastmath<reassoc> : f32
        %s = arith.addf %c, %p fastmath<reassoc> : f32
        affine.store %s, %C[%i, %j] : memref<?x?xf32>
      }
    }
  }
  return
}

// Without the reassoc flag the tiles' order of additions is not the loop's: left as it is.
// RUN: sed 's/ fastmath<reassoc>//' %s > %t.strict.mlir
// RUN: %gemm-opt %t.strict.mlir --function=dyn --index-bit-width=64 "--authorize=roots 0 and 1 are separate,roots 0 and 2 are separate,roots 1 and 2 are separate" --max-level=1 --candidates-per-group=1 --timeout-ms=30000 --max-points=1024 "--scope=3:1:2,4:1:2,5:1:2,dim(0.0):1:2,dim(0.1):1:2,dim(1.0):1:2,dim(1.1):1:2,dim(2.0):1:2,dim(2.1):1:2" -o %t.strict.json
// RUN: systolic-opt %t.strict.mlir --systolic-lower-from-records="nest-records=%t.strict.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=STRICT
// STRICT: remark: GEMM not lowered from its record: nest 0 of dyn: floating-point reassociation is not permitted
