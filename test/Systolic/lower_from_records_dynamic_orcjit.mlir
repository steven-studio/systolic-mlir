// EXPERIMENTAL (branch feat/dynamic-orcjit-hetero). The GEMMs of
// lower_from_records_dynamic.mlir, whose extents are values of the run, lowered from their
// records with dynamic-strategy=orcjit-hetero (Systolic/DynamicGemmJit.h): one call of the
// runtime (runtime/orcjit/systolic_orcjit.h) under the default strategy's run-time test, with
// a template of the nest that the runtime specializes to the run's M, N and K, plans over the
// 1x8x8 + 3x4x4 fleet with the static lowering's planner, compiles (MLIR's ExecutionEngine)
// and caches. What runs here is all of it but the compilation to native code (the lowering,
// the template, and the runtime's steps before it compiles, --systolic-specialize-dynamic-gemm,
// the same functions). The native code, its run and the numbers are the e2e test's
// (test/e2e/affine_c/run_dyn_bounds_orcjit.sh).
//
// REQUIRES: gemm-opt
//
// RUN: %gemm-opt %s --index-bit-width=64 "--authorize=roots 0 and 1 are separate,roots 0 and 2 are separate,roots 1 and 2 are separate" --max-level=1 --candidates-per-group=1 --timeout-ms=30000 --max-points=1024 "--scope=3:1:2,4:1:2,5:1:2,dim(0.0):1:2,dim(0.1):1:2,dim(1.0):1:2,dim(1.1):1:2,dim(2.0):1:2,dim(2.1):1:2" -o %t.json
//
// The default strategy is the same, byte for byte, with dynamic-strategy=tiles and without.
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.json" -o %t.default.mlir
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.json dynamic-strategy=tiles" -o %t.tiles.mlir
// RUN: cmp %t.default.mlir %t.tiles.mlir
// RUN: FileCheck %s --check-prefix=DEFAULT --input-file=%t.default.mlir
// RUN: not grep -q systolic_orcjit_hetero_gemm %t.default.mlir
// DEFAULT: systolic.matmul_tile {{.*}} m = 4 n = 4 k = 4 on @acc_
//
// orcjit-hetero: each GEMM, one call of the runtime under the run-time test of 15 conjuncts,
// with its template, of as many bytes as the remark says, in a constant global.
// RUN: systolic-opt %s --mlir-print-op-on-diagnostic=false --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.json report=true dynamic-strategy=orcjit-hetero jit-template-out=%t.templates.mlir" -o %t.jit.mlir 2> %t.jit.remarks
// RUN: cat %t.jit.remarks %t.jit.mlir | FileCheck %s --check-prefix=CALL
// CALL:      remark: GEMM of nest 0 of dyn with symbolic extents (M argument 3 of the function, verified in [1, 2], N argument 4 of the function, verified in [1, 2], K argument 5 of the function, verified in [1, 2]) lowered from its record for specialization at run time (dynamic-strategy=orcjit-hetero): one call of systolic_orcjit_hetero_gemm under a run-time guard of 15 conjunct(s), with a template of [[BYTES0:[0-9]+]] byte(s); the nest itself runs as written where the guard fails or the call does not run the GEMM
// CALL:      remark: GEMM of nest 0 of dyn_affine with symbolic extents {{.*}} lowered from its record for specialization at run time (dynamic-strategy=orcjit-hetero): one call of systolic_orcjit_hetero_gemm under a run-time guard of 15 conjunct(s), with a template of [[BYTES1:[0-9]+]] byte(s)
// The fleet: each template holds a copy, and no tile is left to refer to the module's.
// CALL:      remark: the module's 4 systolic.device op(s) erased: no systolic.matmul_tile is left to refer to them, and each template of dynamic-strategy=orcjit-hetero holds its own copy
// CALL-LABEL: module {
// CALL-DAG:    memref.global "private" constant @__systolic_jit_template_0 : memref<[[BYTES0]]xi8> = dense<"0x
// CALL-DAG:    memref.global "private" constant @__systolic_jit_template_1 : memref<[[BYTES1]]xi8> = dense<"0x
// CALL-DAG:    func.func private @systolic_orcjit_hetero_gemm(memref<?x?xf32>, memref<?x?xf32>, memref<?x?xf32>, index, index, index, memref<?xi8>) -> i32 attributes {llvm.emit_c_interface}
// CALL-LABEL: func.func @dyn(
// CALL-SAME:    %[[A:[^:]*]]: memref<?x?xf32> {llvm.noalias}, %[[B:[^:]*]]: memref<?x?xf32> {llvm.noalias}, %[[C:[^:]*]]: memref<?x?xf32> {llvm.noalias}, %[[M:[^:]*]]: index, %[[N:[^:]*]]: index, %[[K:[^:]*]]: index)
// The default strategy's test: each extent at least 1, the record's six conjuncts, and the
// six extents the views need.
// CALL:         arith.cmpi sge, %[[M]], %
// CALL:         arith.cmpi sge, %[[N]], %
// CALL:         arith.cmpi sge, %[[K]], %
// CALL-COUNT-12: arith.cmpi uge
// CALL:         %[[OK:.*]] = arith.andi
// CALL-NEXT:    %[[RAN:.*]] = scf.if %[[OK]] -> (i1) {
// CALL-NEXT:      %[[G:.*]] = memref.get_global @__systolic_jit_template_0 : memref<[[BYTES0]]xi8>
// CALL-NEXT:      %[[T:.*]] = memref.cast %[[G]] : memref<[[BYTES0]]xi8> to memref<?xi8>
// CALL-NEXT:      %[[RC:.*]] = func.call @systolic_orcjit_hetero_gemm(%[[A]], %[[B]], %[[C]], %[[M]], %[[N]], %[[K]], %[[T]])
// CALL-NEXT:      %[[NIL:.*]] = arith.constant 0 : i32
// CALL-NEXT:      %[[DONE:.*]] = arith.cmpi eq, %[[RC]], %[[NIL]] : i32
// CALL-NEXT:      scf.yield %[[DONE]] : i1
// CALL-NEXT:    } else {
// CALL-NEXT:      %[[NO:.*]] = arith.constant false
// CALL-NEXT:      scf.yield %[[NO]] : i1
// CALL-NEXT:    }
// The nest as written, where the test fails or the runtime did not run the GEMM.
// CALL:         %[[NOTRAN:.*]] = arith.xori %[[RAN]], %
// CALL-NEXT:    scf.if %[[NOTRAN]] {
// CALL-NEXT:      scf.for %{{.*}} = %{{.*}} to %[[M]] step %
// CALL-NEXT:        scf.for %{{.*}} = %{{.*}} to %[[N]] step %
// CALL-NEXT:          scf.for %{{.*}} = %{{.*}} to %[[K]] step %
// CALL-LABEL: func.func @dyn_affine(
// CALL:         memref.get_global @__systolic_jit_template_1 : memref<[[BYTES1]]xi8>
// CALL:         func.call @systolic_orcjit_hetero_gemm(
// CALL:         scf.if %{{.*}} {
// CALL-NEXT:      affine.for %{{.*}} = 0 to %{{.*}} {
// No tile, no device, and nothing bounds a size from above.
// RUN: FileCheck %s --check-prefix=NOTILE --input-file=%t.jit.mlir
// NOTILE-NOT: systolic.matmul_tile
// NOTILE-NOT: systolic.device
// NOTILE-NOT: arith.cmpi sle
// NOTILE-NOT: arith.cmpi slt
// NOTILE-NOT: arith.cmpi ule
// NOTILE-NOT: arith.cmpi ult
// The program goes on to the LLVM dialect: the call is of the runtime's C interface, and
// nothing of the systolic dialect is left for the translation to LLVM IR.
// RUN: systolic-opt %t.jit.mlir --lower-systolic-matmul-tile-to-fpga | systolic-opt --systolic-runtime-to-llvm | FileCheck %s --check-prefix=CALL-LLVM
// CALL-LLVM-NOT: systolic.
// CALL-LLVM:     llvm.func @_mlir_ciface_systolic_orcjit_hetero_gemm(
// CALL-LLVM-NOT: systolic.
//
// The templates: a module each, with the fleet, the planner's options and the kernel, whose
// copy of the nest is stamped with the depths of I, J and K.
// RUN: FileCheck %s --check-prefix=TEMPLATE --input-file=%t.templates.mlir
// TEMPLATE:      module attributes {systolic.jit.template = {cost_model = "v2", nest = "nest 0 of dyn", operand_path = "v1", scheme = "systolic-orcjit-hetero/1", shared_read_bytes_per_cycle = 0.000000e+00 : f64}} {
// TEMPLATE-NEXT:   systolic.device @acc_8x8_0 rows = 8 cols = 8 dataflow = output_stationary k_max = 16
// TEMPLATE-NEXT:   systolic.device @acc_4x4_0 rows = 4 cols = 4 dataflow = output_stationary k_max = 16
// TEMPLATE-NEXT:   systolic.device @acc_4x4_1 rows = 4 cols = 4 dataflow = output_stationary k_max = 16
// TEMPLATE-NEXT:   systolic.device @acc_4x4_2 rows = 4 cols = 4 dataflow = output_stationary k_max = 16
// TEMPLATE-NEXT:   func.func @systolic_jit_kernel(%[[TA:[^:]*]]: memref<?x?xf32>, %[[TB:[^:]*]]: memref<?x?xf32>, %[[TC:[^:]*]]: memref<?x?xf32>, %[[TM:[^:]*]]: index, %[[TN:[^:]*]]: index, %[[TK:[^:]*]]: index) attributes {llvm.emit_c_interface} {
// TEMPLATE:          scf.for %[[I:.*]] = %{{.*}} to %[[TM]] step %
// TEMPLATE-NEXT:       scf.for %[[J:.*]] = %{{.*}} to %[[TN]] step %
// TEMPLATE-NEXT:         scf.for %[[KK:.*]] = %{{.*}} to %[[TK]] step %
// TEMPLATE-NEXT:           memref.load %[[TC]][%[[I]], %[[J]]]
// TEMPLATE-NEXT:           memref.load %[[TA]][%[[I]], %[[KK]]]
// TEMPLATE-NEXT:           memref.load %[[TB]][%[[KK]], %[[J]]]
// TEMPLATE:          } {systolic.jit.gemm = array<i64: 0, 1, 2>}
// TEMPLATE-NEXT:     return
// TEMPLATE:      // -----
// TEMPLATE-NEXT: module attributes {systolic.jit.template = {cost_model = "v2", nest = "nest 0 of dyn_affine", operand_path = "v1", scheme = "systolic-orcjit-hetero/1", shared_read_bytes_per_cycle = 0.000000e+00 : f64}} {
// TEMPLATE:          affine.for %{{.*}} = 0 to %{{.*}} {
// TEMPLATE:          } {systolic.jit.gemm = array<i64: 0, 1, 2>}
//
// What the runtime does for a shape before it compiles, on both templates: 64x64x64, which
// every array's tile divides, and 13x11x6, which none does. The static lowering's plan puts
// tiles on the 8x8 and on the 4x4s, an exact partition of the box; the nest is gone.
// RUN: systolic-opt %t.templates.mlir --split-input-file --mlir-print-op-on-diagnostic=false "--systolic-specialize-dynamic-gemm=m=64 n=64 k=64 report=true" -o %t.spec64.mlir 2>&1 | FileCheck %s --check-prefix=SPEC64
// SPEC64: remark: GEMM 64x64x64 specialized as 580 exact region(s) on 4 accelerator(s): makespan = 238663 cycles, 145 output block(s); tiles per device: @acc_8x8_0 148 @acc_4x4_0 144 @acc_4x4_1 144 @acc_4x4_2 144
// SPEC64: remark: GEMM 64x64x64 specialized as 580 exact region(s) on 4 accelerator(s): makespan = 238663 cycles, 145 output block(s); tiles per device: @acc_8x8_0 148 @acc_4x4_0 144 @acc_4x4_1 144 @acc_4x4_2 144
// RUN: systolic-opt %t.templates.mlir --split-input-file --mlir-print-op-on-diagnostic=false "--systolic-specialize-dynamic-gemm=m=13 n=11 k=6 report=true" -o %t.spec13.mlir 2>&1 | FileCheck %s --check-prefix=SPEC13
// SPEC13: remark: GEMM 13x11x6 specialized as 6 exact region(s) on 4 accelerator(s): makespan = 1149 cycles, 6 output block(s); tiles per device: @acc_8x8_0 2 @acc_4x4_0 2 @acc_4x4_1 1 @acc_4x4_2 1
// SPEC13: remark: GEMM 13x11x6 specialized as 6 exact region(s) on 4 accelerator(s): makespan = 1149 cycles, 6 output block(s); tiles per device: @acc_8x8_0 2 @acc_4x4_0 2 @acc_4x4_1 1 @acc_4x4_2 1
// RUN: FileCheck %s --check-prefix=SPEC13-IR --input-file=%t.spec13.mlir
// SPEC13-IR-LABEL: func.func @systolic_jit_kernel(
// SPEC13-IR-SAME:    %[[SA:[^:]*]]: memref<?x?xf32>, %[[SB:[^:]*]]: memref<?x?xf32>, %[[SC:[^:]*]]: memref<?x?xf32>
// SPEC13-IR-NOT:     scf.for
// SPEC13-IR:         memref.subview %[[SA]][0, 0] [13, 6] [1, 1]
// SPEC13-IR:         memref.subview %[[SB]][0, 0] [6, 11] [1, 1]
// SPEC13-IR:         %[[SCV:.*]] = memref.subview %[[SC]][0, 0] [13, 11] [1, 1]
// SPEC13-IR:         systolic.matmul_tile {{.*}} m = 8 n = 8 k = 6 on @acc_8x8_0
// SPEC13-IR:         systolic.matmul_tile {{.*}} on @acc_4x4_
// SPEC13-IR:         bufferization.materialize_in_destination %{{.*}} in restrict writable %[[SCV]]
// SPEC13-IR-NOT:     scf.for
// SPEC13-IR:         return
// SPEC13-IR-LABEL: func.func @systolic_jit_kernel(
// SPEC13-IR-NOT:     affine.for
// SPEC13-IR:         systolic.matmul_tile {{.*}} on @acc_8x8_0
// SPEC13-IR:         return
// And on to the LLVM dialect, as the runtime lowers it before the JIT: the kernel's C
// interface, which the runtime looks up, and one call of the FPGA runtime per tile.
// RUN: systolic-opt %t.templates.mlir --split-input-file "--systolic-specialize-dynamic-gemm=m=13 n=11 k=6" | systolic-opt --split-input-file --lower-systolic-matmul-tile-to-fpga | systolic-opt --split-input-file --systolic-runtime-to-llvm | FileCheck %s --check-prefix=SPEC13-LLVM
// SPEC13-LLVM:         llvm.func @fpga_matmul_tiled_auto_scheduled(
// SPEC13-LLVM:         llvm.func @systolic_jit_kernel(
// SPEC13-LLVM-COUNT-6:   llvm.call @fpga_matmul_tiled_auto_scheduled(
// SPEC13-LLVM-NOT:       llvm.call @fpga_matmul_tiled_auto_scheduled(
// SPEC13-LLVM:         llvm.func @_mlir_ciface_systolic_jit_kernel(
// SPEC13-LLVM:       // -----
// SPEC13-LLVM:         llvm.func @systolic_jit_kernel(
// SPEC13-LLVM-COUNT-6:   llvm.call @fpga_matmul_tiled_auto_scheduled(
// SPEC13-LLVM-NOT:       llvm.call @fpga_matmul_tiled_auto_scheduled(
// SPEC13-LLVM:         llvm.func @_mlir_ciface_systolic_jit_kernel(
//
// 257x129x65, which no array's tile divides, on the template of @dyn: the 8x8 and the 4x4s
// all get tiles. (On both templates and with the numbers: the e2e test.)
// RUN: sed '/^\/\/ -----$/,$d' %t.templates.mlir > %t.template0.mlir
// RUN: not cmp -s %t.templates.mlir %t.template0.mlir
// RUN: systolic-opt %t.template0.mlir --mlir-print-op-on-diagnostic=false "--systolic-specialize-dynamic-gemm=m=257 n=129 k=65 report=true" -o %t.spec257.mlir 2>&1 | FileCheck %s --check-prefix=SPEC257
// SPEC257: remark: GEMM 257x129x65 specialized as 6120 exact region(s) on 4 accelerator(s): makespan = 2605714 cycles, 1224 output block(s); tiles per device: @acc_8x8_0 1535 @acc_4x4_0 1530 @acc_4x4_1 1530 @acc_4x4_2 1525
// RUN: FileCheck %s --check-prefix=SPEC257-IR --input-file=%t.spec257.mlir
// SPEC257-IR-NOT: scf.for
// SPEC257-IR:     memref.subview %{{.*}}[0, 0] [257, 65] [1, 1]
// SPEC257-IR:     memref.subview %{{.*}}[0, 0] [65, 129] [1, 1]
// SPEC257-IR:     memref.subview %{{.*}}[0, 0] [257, 129] [1, 1]
// SPEC257-IR-DAG: systolic.matmul_tile {{.*}} on @acc_8x8_0
// SPEC257-IR-DAG: systolic.matmul_tile {{.*}} on @acc_4x4_0
// SPEC257-IR-DAG: systolic.matmul_tile {{.*}} on @acc_4x4_1
// SPEC257-IR-DAG: systolic.matmul_tile {{.*}} on @acc_4x4_2
// SPEC257-IR-NOT: scf.for
//
// Refused. Without a fleet: nothing to plan over at run time, and the nest is left as it is.
// RUN: systolic-opt %s --systolic-lower-from-records="nest-records=%t.json report=true dynamic-strategy=orcjit-hetero" -o %t.nofleet.mlir 2>&1 | FileCheck %s --check-prefix=NOFLEET
// NOFLEET: remark: GEMM not lowered from its record: nest 0 of dyn: dynamic-strategy=orcjit-hetero plans the GEMM at run time over the module's systolic.device fleet, and the module declares none
// NOFLEET: remark: GEMM not lowered from its record: nest 0 of dyn_affine: dynamic-strategy=orcjit-hetero plans the GEMM at run time over the module's systolic.device fleet, and the module declares none
// RUN: FileCheck %s --check-prefix=LEFT --input-file=%t.nofleet.mlir
// LEFT-NOT: systolic_orcjit_hetero_gemm
// LEFT-NOT: scf.if
// A strategy the pass does not know.
// RUN: not systolic-opt %s --systolic-lower-from-records="nest-records=%t.json dynamic-strategy=bogus" -o /dev/null 2>&1 | FileCheck %s --check-prefix=BAD-STRATEGY
// BAD-STRATEGY: error: systolic-lower-from-records: dynamic-strategy is tiles (the default) or orcjit-hetero, not 'bogus'
// An extent of 0 (the run-time test never calls the runtime with one).
// RUN: not systolic-opt %t.template0.mlir "--systolic-specialize-dynamic-gemm=m=0 n=4 k=4" -o /dev/null 2>&1 | FileCheck %s --check-prefix=ZERO
// ZERO: error: systolic-specialize-dynamic-gemm: M = 0, and the kernel runs where every extent is at least 1 (the run-time test)
// A module that is no template.
// RUN: not systolic-opt %s "--systolic-specialize-dynamic-gemm=m=4 n=4 k=4" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NOT-TEMPLATE
// NOT-TEMPLATE: error: systolic-specialize-dynamic-gemm: the module is no template of systolic-orcjit-hetero/1
// A template whose nest has lost its stamp: nothing says which loops are I, J and K.
// RUN: sed 's/ {systolic.jit.gemm = array<i64: 0, 1, 2>}//' %t.template0.mlir > %t.nostamp.mlir
// RUN: not cmp -s %t.template0.mlir %t.nostamp.mlir
// RUN: not systolic-opt %t.nostamp.mlir "--systolic-specialize-dynamic-gemm=m=4 n=4 k=4" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NOSTAMP
// NOSTAMP: error: systolic-specialize-dynamic-gemm: the template's kernel has 0 stamped nest(s), and has one
// A template whose loop of I starts at 1: it is not the box 0..M the plan covers.
// RUN: sed 's/scf.for %arg6 = %c0 to %arg3/scf.for %arg6 = %c1 to %arg3/' %t.template0.mlir > %t.from1.mlir
// RUN: not cmp -s %t.template0.mlir %t.from1.mlir
// RUN: not systolic-opt %t.from1.mlir "--systolic-specialize-dynamic-gemm=m=4 n=4 k=4" -o /dev/null 2>&1 | FileCheck %s --check-prefix=FROM1
// FROM1: error: systolic-specialize-dynamic-gemm: the loop of I of the stamped nest does not run from 0 by 1 to 4 (M is not materialized as that constant)
// A program with a function of its own that has the entry point's name and type: a call
// would reach it in place of the runtime. Refused; the nests and the fleet are left as they
// are.
// RUN: cat %s %S/Inputs/orcjit_own_callee.mlir > %t.own.mlir
// RUN: systolic-opt %t.own.mlir --mlir-print-op-on-diagnostic=false --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.json report=true dynamic-strategy=orcjit-hetero" -o %t.own.out.mlir 2>&1 | FileCheck %s --check-prefix=OWN
// OWN: remark: GEMM not lowered from its record: nest 0 of dyn: the module has a symbol @systolic_orcjit_hetero_gemm of its own, which a call of the runtime's entry point would reach in its place
// OWN: remark: GEMM not lowered from its record: nest 0 of dyn_affine: the module has a symbol @systolic_orcjit_hetero_gemm of its own, which a call of the runtime's entry point would reach in its place
// RUN: FileCheck %s --check-prefix=OWN-IR --input-file=%t.own.out.mlir
// OWN-IR-NOT:  __systolic_jit_template
// OWN-IR-NOT:  scf.if
// OWN-IR:      systolic.device @acc_8x8_0
// OWN-IR-NOT:  __systolic_jit_template
// OWN-IR-NOT:  scf.if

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
