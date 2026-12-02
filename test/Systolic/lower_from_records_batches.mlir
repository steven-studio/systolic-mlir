// --systolic-lower-from-records on the second reading of a record (Systolic/NestRecordChecks.h,
// RecordReading::Batches; Systolic/NestRecordLowering.h, "A second reading"), and on two records
// the research recognizer has only since it completes an order and offers the loop counters as
// a family (gemm-opt-mlir: SynthesisOptions::completeOrders, counterBatchFamily).
//
// Ordered output batches. @r1_adjacent is C[i + j] += A[i][k] * B[k][j] with i and j tiled, each
// tile loop directly around its window (test/SystolicCC/affine_tiled_min.c). Its record is a box
// of 7 x 6 x 6 whose one refusal is that two logical outputs may share a cell of C (i + j is one
// cell at several (i, j)). The first reading of such a record is the scatter-add's, which reads
// loops of constant bounds and step 1 and does not read a tiling. The record is then read once
// more: its outermost level, I, as a batch level. The loop of I is kept, and each of its
// iterations is a GEMM of 1 x 6 x 6 over J and K, in the nest's order; within one iteration C's
// view is one to one (C[i + j] at one i), which is checked as for any batch. The tile loop and
// its window are read as the one loop they are only when the windows, evaluated at every tile,
// are each nonempty and each begin where the one before ends:
//
//   @r1_overlap      the windows of i are [ii, min(ii + 5, 7)): row 4 is in two tiles. Refused.
//   @r1_gap          the windows of j are [jj, min(jj + 3, 6)): column 3 is in none. Refused.
//   @r1_empty        the tile loop of i goes on to 8, where the window [8, min(12, 7)) is empty.
//                    Refused: the windows are not all one range. (The nest computes what
//                    @r1_adjacent does, and its own record is the same box; a tile that runs
//                    nothing is not read, and the nest is left as it is.)
//   @r1_interleaved  the loops are ii, jj, i, j, k: no tile loop is directly around its window,
//                    and with them one around the other a cell's contributions come in another
//                    order. Refused: the outermost loop is no loop the batch reading takes.
//   @r1_tileread     A's row is written %ii + %i - %ii: the tile loop's counter is read by an
//                    index, so the two loops are not read as one. Refused.
//   @r1_rows         C[i] += A[i][k] * B[k][j] with i tiled, under the record of @rows (the same
//                    update in plain loops, a box whose outputs may share a cell): every j of
//                    one i writes one cell, so C's view is not one to one within an iteration
//                    of I. Refused. (@rows itself, in plain loops, is the scatter-add's.)
//
// These six are judged under a record that passes every check of a record by itself:
// @r1_adjacent's (or @rows's), with the nest's own binding (Inputs/edit_nest_records.py,
// transplant). What refuses is then a check of the nest.
//
// Every loop a batch loop. @test2_box is C[i + j - 2k][i + 2j + k] += A[i + j - 2k][i + j + k] *
// B[i + j + k][i + 2j + k] over a box (test/SystolicCC/affine_skewed_views.c, sv_test2_box): no
// two of its indices separate the factors, and its only decomposition has every loop on the
// batch axis. The research recognizer's search finds no family for it; it then offers the family
// of the loop counters, which its checkers prove exact, and the record is pointwise (P the three
// loops; I, J and K without a level). The product scatter-add takes a pointwise record whose A
// and B share one loop, which these do not. Read once more, the record is a batched GEMM whose
// three coordinates have one value each: the loops stay where they are, and each of their 96
// iterations is one multiply-accumulate, a GEMM of 1 x 1 x 1 on the elements the record's closed
// forms name. @ewise2 (two loops) is read so at once, its record being no pointwise one of three
// loops; @ewise4 has four batch levels, one more than the lowering keeps. A pointwise record
// whose coordinates are not verified over the scope has no second reading.
//
// That reading is sound, and it is a policy whether to make it: an element-wise nest has no
// reduction for an array to run, and every iteration costs an invocation. It is made only with
// the pass's scalar-elementwise=true (systolic-cc: --allow-scalar-elementwise-offload). By
// default such a nest is left as it is, and the remark says which option lowers it.
//
// @once_const is one multiply-accumulate in two loops that run once each
// (affine_skewed_views.c, sv_once_const): its record has the inner loop's counter as the one
// coordinate, on I, of one value, and J and K without a level. @d8 is test/SystolicCC/depth.c's:
// I, J and K each over two loops that are not next to each other, and two loops that repeat the
// GEMM; its record has the outer digit of each coordinate as a level before the coordinate's
// own, which is what orders its events.
//
// Inputs/lower_from_records_batches.json is what gemm-opt-mlir's `gemm-opt` says of this file
// (every pair of roots authorized, 64-bit index, four candidates a group).
//
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/lower_from_records_batches.json report=true" -o %t.mlir 2>&1 | FileCheck %s --check-prefix=REMARK
// REMARK: remark: GEMM 1x6x6 of nest 0 of r1_adjacent lowered from its record as 2 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; ordered output batches: two outputs of the record may share a cell of C, so the loop of I, the nest's outermost, is kept as a batch loop, one GEMM per iteration in the nest's order, C's view one to one within each; batch loop 0 is a tiling, 2 tile(s) by 4 whose windows cover 0 to 7 once; loop 0 of the band is a tiling, 2 tile(s) by 4 whose windows cover 0 to 6 once){{.*}}, batched: 7 batch iteration(s) of 1 batch loop(s)
// REMARK: remark: GEMM not lowered from its record: nest 0 of test2_box: with a pointwise record, A must read two loops, B two, and one of them both; and read as a batched GEMM: every loop of the nest is a batch loop and each of its iterations is one multiply-accumulate (an element-wise nest: a GEMM of 1 x 1 x 1 per iteration), which is lowered only with scalar-elementwise=true
// REMARK: remark: GEMM 1x1x1 of nest 0 of once_const lowered from its record as 1 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; J has one value and no loop; K has one value and no loop)
// REMARK: remark: GEMM 8x8x8 of nest 0 of d8 lowered from its record as {{[0-9]+}} exact region(s) (formulas: {{.*}}; I counted over two loops; J counted over two loops; K counted over two loops; 2 loop(s) that repeat the GEMM kept around the tiles){{.*}}the enclosing loops run it 4 time(s)
// REMARK: remark: GEMM not lowered from its record: nest 0 of ewise2: every loop of the nest is a batch loop and each of its iterations is one multiply-accumulate (an element-wise nest: a GEMM of 1 x 1 x 1 per iteration), which is lowered only with scalar-elementwise=true
// REMARK: remark: GEMM not lowered from its record: nest 0 of ewise4: every loop of the nest is a batch loop and each of its iterations is one multiply-accumulate (an element-wise nest: a GEMM of 1 x 1 x 1 per iteration), which is lowered only with scalar-elementwise=true
// REMARK: remark: GEMM 7x6x6 of nest 0 of rows lowered from its record as {{[0-9]+}} exact region(s) (scatter-add: C's address re-emitted at run time, with collisions
// REMARK: remark: GEMM not lowered from its record: nest 0 of r1_tileread: a loop of the nest has no constant bounds, a step other than 1, or results; and read as a batched GEMM: batch loop 0 of the nest is no affine.for of constant bounds and step 1 that runs
// REMARK: remark: GEMM not lowered from its record: nest 0 of r1_empty: a loop of the nest has no constant bounds, a step other than 1, or results; and read as a batched GEMM: the windows of batch loop 0 of the nest are not all one range: the window at the tile 8 is empty, [8, 7)
//
// RUN: FileCheck %s --check-prefix=IR --input-file=%t.mlir
// @r1_adjacent: the loop of I around the tiles, over the range its windows cover; A's row and
// C's window of that iteration; J in two tiles.
// IR:       #[[ROW:map[0-9]*]] = affine_map<(d0) -> (d0 * 6)>
// IR:       #[[CELL:map[0-9]*]] = affine_map<(d0) -> (d0)>
// IR-LABEL: func.func @r1_adjacent
// IR-NEXT:  affine.for %[[I:.*]] = 0 to 7 {
// IR-NEXT:    %[[AT:.*]] = affine.apply #[[ROW]](%[[I]])
// IR-NEXT:    memref.reinterpret_cast %{{.*}} to offset: [%[[AT]]], sizes: [1, 6], strides: [1, 1] : memref<7x6xf32>
// IR:         %[[CT:.*]] = affine.apply #[[CELL]](%[[I]])
// IR-NEXT:    memref.reinterpret_cast %{{.*}} to offset: [%[[CT]]], sizes: [1, 6], strides: [1, 1] : memref<12xf32>
// IR:         systolic.matmul_tile {{.*}} m = 1 n = 4 k = 6
// IR:         systolic.matmul_tile {{.*}} m = 1 n = 2 k = 6
// IR-NOT:     affine.for
// IR-LABEL: func.func @test2_box
// IR:       affine.for %{{.*}} = 2 to 10 {
// IR:       arith.mulf
// IR-NOT:   systolic.matmul_tile
// IR-LABEL: func.func @once_const
// IR-NEXT:  memref.reinterpret_cast %{{.*}} to offset: [4], sizes: [1, 1], strides: [1, 1] : memref<2x4xf32>
// IR:       memref.reinterpret_cast %{{.*}} to offset: [0], sizes: [1, 1], strides: [1, 1] : memref<1x4xf32>
// IR:       memref.reinterpret_cast %{{.*}} to offset: [8], sizes: [1, 1], strides: [1, 1] : memref<3x4xf32>
// IR:       systolic.matmul_tile {{.*}} m = 1 n = 1 k = 1
// IR-LABEL: func.func @d8
// IR-NEXT:  affine.for %{{.*}} = 0 to 2 {
// IR-NEXT:    affine.for %{{.*}} = 0 to 2 {
// IR:           systolic.matmul_tile {{.*}} m = 8 n = 8 k = 8
// IR-LABEL: func.func @ewise2
// IR:       arith.mulf
// IR-NOT:   systolic.matmul_tile
// The element-wise nests, above and @ewise4, and the nests refused under their own records are
// as they were.
// IR-LABEL: func.func @ewise4
// IR:       arith.mulf
// IR-LABEL: func.func @r1_tileread
// IR:       affine.for %{{.*}} = 0 to 7 step 4 {
// IR:       arith.mulf
//
// With scalar-elementwise=true: the element-wise nests of three loops at most are lowered, one
// multiply-accumulate per iteration; the others are what they were without it.
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/lower_from_records_batches.json report=true scalar-elementwise=true" -o %t.ew.mlir 2>&1 | FileCheck %s --check-prefix=SCALAR
// SCALAR: remark: GEMM 1x6x6 of nest 0 of r1_adjacent lowered from its record as 2 exact region(s)
// SCALAR: remark: GEMM 1x1x1 of nest 0 of test2_box lowered from its record as 1 exact region(s) (formulas: {{.*}}; I has one value and no loop; J has one value and no loop; K has one value and no loop; every loop of the nest a batch loop, one multiply-accumulate per iteration in the nest's order){{.*}}, batched: 96 batch iteration(s) of 3 batch loop(s)
// SCALAR: remark: GEMM 1x1x1 of nest 0 of once_const lowered from its record as 1 exact region(s)
// SCALAR: remark: GEMM 8x8x8 of nest 0 of d8 lowered from its record
// SCALAR: remark: GEMM 1x1x1 of nest 0 of ewise2 lowered from its record as 1 exact region(s) (formulas: {{.*}}; every loop of the nest a batch loop, one multiply-accumulate per iteration in the nest's order){{.*}}, batched: 24 batch iteration(s) of 2 batch loop(s)
// SCALAR: remark: GEMM not lowered from its record: nest 0 of ewise4: the record has 4 batch levels, and the lowering keeps one to three batch loops
// RUN: FileCheck %s --check-prefix=SCALARIR --input-file=%t.ew.mlir
// @test2_box: the element offsets of A[i + j - 2k][i + j + k] in 15 x 16, of
// B[i + j + k][i + 2j + k] in 16 x 21 and of C[i + j - 2k][i + 2j + k] in 15 x 21.
// SCALARIR:       #[[A:map[0-9]*]] = affine_map<(d0, d1, d2) -> (d0 * 17 + d1 * 17 - d2 * 31)>
// SCALARIR:       #[[B:map[0-9]*]] = affine_map<(d0, d1, d2) -> (d0 * 22 + d1 * 23 + d2 * 22)>
// SCALARIR:       #[[C:map[0-9]*]] = affine_map<(d0, d1, d2) -> (d0 * 22 + d1 * 23 - d2 * 41)>
// SCALARIR-LABEL: func.func @test2_box
// SCALARIR-NEXT:  affine.for %[[TI:.*]] = 2 to 10 {
// SCALARIR-NEXT:    affine.for %[[TJ:.*]] = 0 to 6 {
// SCALARIR-NEXT:      affine.for %[[TK:.*]] = 0 to 2 {
// SCALARIR-NEXT:        %[[OA:.*]] = affine.apply #[[A]](%[[TI]], %[[TJ]], %[[TK]])
// SCALARIR-NEXT:        memref.reinterpret_cast %{{.*}} to offset: [%[[OA]]], sizes: [1, 1], strides: [1, 1] : memref<15x16xf32>
// SCALARIR:             %[[OB:.*]] = affine.apply #[[B]](%[[TI]], %[[TJ]], %[[TK]])
// SCALARIR-NEXT:        memref.reinterpret_cast %{{.*}} to offset: [%[[OB]]], sizes: [1, 1], strides: [1, 1] : memref<16x21xf32>
// SCALARIR:             %[[OC:.*]] = affine.apply #[[C]](%[[TI]], %[[TJ]], %[[TK]])
// SCALARIR-NEXT:        memref.reinterpret_cast %{{.*}} to offset: [%[[OC]]], sizes: [1, 1], strides: [1, 1] : memref<15x21xf32>
// SCALARIR:             systolic.matmul_tile {{.*}} m = 1 n = 1 k = 1
// SCALARIR-NOT:         systolic.matmul_tile
// SCALARIR-LABEL: func.func @once_const
// SCALARIR-LABEL: func.func @ewise2
// SCALARIR-NEXT:  affine.for %{{.*}} = 0 to 4 {
// SCALARIR-NEXT:    affine.for %{{.*}} = 0 to 6 {
// SCALARIR:           systolic.matmul_tile {{.*}} m = 1 n = 1 k = 1
// SCALARIR-LABEL: func.func @ewise4
// SCALARIR:       arith.mulf
//
// The windows, under @r1_adjacent's record: an overlap, a value left out, an empty window, tile
// loops that are not directly around their windows.
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/lower_from_records_batches.json transplant-r1_overlap %S/Inputs/lower_from_records_batches.json r1_adjacent > %t.overlap.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.overlap.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=OVERLAP
// OVERLAP: remark: GEMM not lowered from its record: nest 0 of r1_overlap: a loop of the nest has no constant bounds, a step other than 1, or results; and read as a batched GEMM: the windows of batch loop 0 of the nest overlap: the window at the tile 4 begins at 4, and the one before ends at 5
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/lower_from_records_batches.json transplant-r1_gap %S/Inputs/lower_from_records_batches.json r1_adjacent > %t.gap.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.gap.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=GAP
// GAP: remark: GEMM not lowered from its record: nest 0 of r1_gap: a loop of the nest has no constant bounds, a step other than 1, or results; and read as a batched GEMM: the windows of loop 0 of the band of the nest leave values out: the window at the tile 4 begins at 4, and the one before ends at 3
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/lower_from_records_batches.json transplant-r1_empty %S/Inputs/lower_from_records_batches.json r1_adjacent > %t.empty.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.empty.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=EMPTY
// EMPTY: remark: GEMM not lowered from its record: nest 0 of r1_empty: a loop of the nest has no constant bounds, a step other than 1, or results; and read as a batched GEMM: the windows of batch loop 0 of the nest are not all one range: the window at the tile 8 is empty, [8, 7)
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/lower_from_records_batches.json transplant-r1_interleaved %S/Inputs/lower_from_records_batches.json r1_adjacent > %t.interleaved.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.interleaved.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=INTERLEAVED
// INTERLEAVED: remark: GEMM not lowered from its record: nest 0 of r1_interleaved: a loop of the nest has no constant bounds, a step other than 1, or results; and read as a batched GEMM: batch loop 0 of the nest is no affine.for of constant bounds and step 1 that runs
//
// C's cells within one batch iteration, under @rows's record: every j of one i writes C[i].
// And @r1_adjacent's record on that nest, whose C it does not describe.
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/lower_from_records_batches.json transplant-r1_rows %S/Inputs/lower_from_records_batches.json rows > %t.rows.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.rows.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=ROWS
// ROWS: remark: GEMM not lowered from its record: nest 0 of r1_rows: a loop of the nest has no constant bounds, a step other than 1, or results; and read as a batched GEMM: the view of C has the element stride 0 along J, and an explicit view takes positive strides
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/lower_from_records_batches.json transplant-r1_rows %S/Inputs/lower_from_records_batches.json r1_adjacent > %t.othernest.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.othernest.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=OTHERNEST
// OTHERNEST: remark: GEMM not lowered from its record: nest 0 of r1_rows: a loop of the nest has no constant bounds, a step other than 1, or results; and read as a batched GEMM: dimension 0 of the record's view of C is not the nest's index
//
// The record by itself. Each function is one line of the file, @r1_adjacent's line 2 and
// @test2_box's line 3. A record that says more than that outputs may share a cell has neither
// reading; one that is no box has none; a pointwise record whose coordinates are not verified
// over the scope keeps its first reading, which does not take this nest, and has no second
// (with scalar-elementwise=true, so that it is the record that is refused and not the policy).
// RUN: sed '2s/"refusals":\["two logical outputs may share a cell of C/"refusals":["another reason","two logical outputs may share a cell of C/' %S/Inputs/lower_from_records_batches.json > %t.more.json
// RUN: not cmp -s %S/Inputs/lower_from_records_batches.json %t.more.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.more.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=MORE
// MORE: remark: GEMM not lowered from its record: nest 0 of r1_adjacent: the record's status is VERIFIED_NOT_MAPPED: another reason{{$}}
// RUN: sed '2s/"box":true/"box":false/' %S/Inputs/lower_from_records_batches.json > %t.nobox.json
// RUN: not cmp -s %S/Inputs/lower_from_records_batches.json %t.nobox.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.nobox.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NOBOX
// NOBOX: remark: GEMM not lowered from its record: nest 0 of r1_adjacent: the record's domain is no box{{$}}
// RUN: sed '3s/"logical_tier":"SYMBOLIC"/"logical_tier":"PROPOSED"/' %S/Inputs/lower_from_records_batches.json > %t.logical.json
// RUN: not cmp -s %S/Inputs/lower_from_records_batches.json %t.logical.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.logical.json report=true scalar-elementwise=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=LOGICAL
// LOGICAL: remark: GEMM not lowered from its record: nest 0 of test2_box: with a pointwise record, A must read two loops, B two, and one of them both{{$}}
// A view of the pointwise record that is not the nest's index (C's row with j twice), with the
// option: the element-wise reading compares the record's views with the nest's indices too.
// RUN: sed '3s/"form":"level0 + level1 - 2\*level2"/"form":"level0 + 2*level1 - 2*level2"/; 3s/{"coefficient":1,"level":1},{"coefficient":-2,"level":2}/{"coefficient":2,"level":1},{"coefficient":-2,"level":2}/' %S/Inputs/lower_from_records_batches.json > %t.view.json
// RUN: not cmp -s %S/Inputs/lower_from_records_batches.json %t.view.json
// RUN: systolic-opt %s --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.view.json report=true scalar-elementwise=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=VIEW
// VIEW: remark: GEMM not lowered from its record: nest 0 of test2_box: with a pointwise record, A must read two loops, B two, and one of them both; and read as a batched GEMM: dimension 0 of the record's view of {{[AC]}} is not the nest's index

func.func @r1_adjacent(%A: memref<7x6xf32> {llvm.noalias}, %B: memref<6x6xf32> {llvm.noalias}, %C: memref<12xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 7 step 4 {
    affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 4, 7)>(%ii) {
      affine.for %jj = 0 to 6 step 4 {
        affine.for %j = affine_map<(d0) -> (d0)>(%jj) to min affine_map<(d0) -> (d0 + 4, 6)>(%jj) {
          affine.for %k = 0 to 6 {
            %c = affine.load %C[%i + %j] : memref<12xf32>
            %a = affine.load %A[%i, %k] : memref<7x6xf32>
            %b = affine.load %B[%k, %j] : memref<6x6xf32>
            %p = arith.mulf %a, %b fastmath<reassoc> : f32
            %s = arith.addf %c, %p fastmath<reassoc> : f32
            affine.store %s, %C[%i + %j] : memref<12xf32>
          }
        }
      }
    }
  }
  return
}

func.func @test2_box(%A: memref<15x16xf32> {llvm.noalias}, %B: memref<16x21xf32> {llvm.noalias}, %C: memref<15x21xf32> {llvm.noalias}) {
  affine.for %i = 2 to 10 {
    affine.for %j = 0 to 6 {
      affine.for %k = 0 to 2 {
        %c = affine.load %C[%i + %j - 2 * %k, %i + 2 * %j + %k] : memref<15x21xf32>
        %a = affine.load %A[%i + %j - 2 * %k, %i + %j + %k] : memref<15x16xf32>
        %b = affine.load %B[%i + %j + %k, %i + 2 * %j + %k] : memref<16x21xf32>
        %p = arith.mulf %a, %b fastmath<reassoc> : f32
        %s = arith.addf %c, %p fastmath<reassoc> : f32
        affine.store %s, %C[%i + %j - 2 * %k, %i + 2 * %j + %k] : memref<15x21xf32>
      }
    }
  }
  return
}

func.func @once_const(%A: memref<2x4xf32> {llvm.noalias}, %B: memref<1x4xf32> {llvm.noalias}, %C: memref<3x4xf32> {llvm.noalias}) {
  affine.for %k = 1 to 2 {
    affine.for %i = 0 to 1 {
      %c = affine.load %C[2, 0] : memref<3x4xf32>
      %a = affine.load %A[1, 0] : memref<2x4xf32>
      %b = affine.load %B[0, 0] : memref<1x4xf32>
      %p = arith.mulf %a, %b fastmath<reassoc> : f32
      %s = arith.addf %c, %p fastmath<reassoc> : f32
      affine.store %s, %C[2, 0] : memref<3x4xf32>
    }
  }
  return
}

func.func @d8(%A: memref<8x8xf32> {llvm.noalias}, %B: memref<8x8xf32> {llvm.noalias}, %C: memref<8x8xf32> {llvm.noalias}) {
  affine.for %r0 = 0 to 2 {
    affine.for %i0 = 0 to 2 {
      affine.for %j0 = 0 to 2 {
        affine.for %r1 = 0 to 2 {
          affine.for %k0 = 0 to 2 {
            affine.for %i1 = 0 to 4 {
              affine.for %j1 = 0 to 4 {
                affine.for %k1 = 0 to 4 {
                  %c = affine.load %C[4 * %i0 + %i1, 4 * %j0 + %j1] : memref<8x8xf32>
                  %a = affine.load %A[4 * %i0 + %i1, 4 * %k0 + %k1] : memref<8x8xf32>
                  %b = affine.load %B[4 * %k0 + %k1, 4 * %j0 + %j1] : memref<8x8xf32>
                  %p = arith.mulf %a, %b fastmath<reassoc> : f32
                  %s = arith.addf %c, %p fastmath<reassoc> : f32
                  affine.store %s, %C[4 * %i0 + %i1, 4 * %j0 + %j1] : memref<8x8xf32>
                }
              }
            }
          }
        }
      }
    }
  }
  return
}

func.func @ewise2(%A: memref<4x6xf32> {llvm.noalias}, %B: memref<4x6xf32> {llvm.noalias}, %C: memref<4x6xf32> {llvm.noalias}) {
  affine.for %i = 0 to 4 {
    affine.for %j = 0 to 6 {
      %c = affine.load %C[%i, %j] : memref<4x6xf32>
      %a = affine.load %A[%i, %j] : memref<4x6xf32>
      %b = affine.load %B[%i, %j] : memref<4x6xf32>
      %p = arith.mulf %a, %b fastmath<reassoc> : f32
      %s = arith.addf %c, %p fastmath<reassoc> : f32
      affine.store %s, %C[%i, %j] : memref<4x6xf32>
    }
  }
  return
}

func.func @ewise4(%A: memref<2x2x2x2xf32> {llvm.noalias}, %B: memref<2x2x2x2xf32> {llvm.noalias}, %C: memref<2x2x2x2xf32> {llvm.noalias}) {
  affine.for %a0 = 0 to 2 {
    affine.for %a1 = 0 to 2 {
      affine.for %a2 = 0 to 2 {
        affine.for %a3 = 0 to 2 {
          %c = affine.load %C[%a0, %a1, %a2, %a3] : memref<2x2x2x2xf32>
          %a = affine.load %A[%a0, %a1, %a2, %a3] : memref<2x2x2x2xf32>
          %b = affine.load %B[%a0, %a1, %a2, %a3] : memref<2x2x2x2xf32>
          %p = arith.mulf %a, %b fastmath<reassoc> : f32
          %s = arith.addf %c, %p fastmath<reassoc> : f32
          affine.store %s, %C[%a0, %a1, %a2, %a3] : memref<2x2x2x2xf32>
        }
      }
    }
  }
  return
}

func.func @rows(%A: memref<7x6xf32> {llvm.noalias}, %B: memref<6x6xf32> {llvm.noalias}, %C: memref<12xf32> {llvm.noalias}) {
  affine.for %i = 0 to 7 {
    affine.for %j = 0 to 6 {
      affine.for %k = 0 to 6 {
        %c = affine.load %C[%i] : memref<12xf32>
        %a = affine.load %A[%i, %k] : memref<7x6xf32>
        %b = affine.load %B[%k, %j] : memref<6x6xf32>
        %p = arith.mulf %a, %b fastmath<reassoc> : f32
        %s = arith.addf %c, %p fastmath<reassoc> : f32
        affine.store %s, %C[%i] : memref<12xf32>
      }
    }
  }
  return
}

func.func @r1_overlap(%A: memref<7x6xf32> {llvm.noalias}, %B: memref<6x6xf32> {llvm.noalias}, %C: memref<12xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 7 step 4 {
    affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 5, 7)>(%ii) {
      affine.for %jj = 0 to 6 step 4 {
        affine.for %j = affine_map<(d0) -> (d0)>(%jj) to min affine_map<(d0) -> (d0 + 4, 6)>(%jj) {
          affine.for %k = 0 to 6 {
            %c = affine.load %C[%i + %j] : memref<12xf32>
            %a = affine.load %A[%i, %k] : memref<7x6xf32>
            %b = affine.load %B[%k, %j] : memref<6x6xf32>
            %p = arith.mulf %a, %b fastmath<reassoc> : f32
            %s = arith.addf %c, %p fastmath<reassoc> : f32
            affine.store %s, %C[%i + %j] : memref<12xf32>
          }
        }
      }
    }
  }
  return
}

func.func @r1_gap(%A: memref<7x6xf32> {llvm.noalias}, %B: memref<6x6xf32> {llvm.noalias}, %C: memref<12xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 7 step 4 {
    affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 4, 7)>(%ii) {
      affine.for %jj = 0 to 6 step 4 {
        affine.for %j = affine_map<(d0) -> (d0)>(%jj) to min affine_map<(d0) -> (d0 + 3, 6)>(%jj) {
          affine.for %k = 0 to 6 {
            %c = affine.load %C[%i + %j] : memref<12xf32>
            %a = affine.load %A[%i, %k] : memref<7x6xf32>
            %b = affine.load %B[%k, %j] : memref<6x6xf32>
            %p = arith.mulf %a, %b fastmath<reassoc> : f32
            %s = arith.addf %c, %p fastmath<reassoc> : f32
            affine.store %s, %C[%i + %j] : memref<12xf32>
          }
        }
      }
    }
  }
  return
}

func.func @r1_interleaved(%A: memref<7x6xf32> {llvm.noalias}, %B: memref<6x6xf32> {llvm.noalias}, %C: memref<12xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 7 step 4 {
    affine.for %jj = 0 to 6 step 4 {
      affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 4, 7)>(%ii) {
        affine.for %j = affine_map<(d0) -> (d0)>(%jj) to min affine_map<(d0) -> (d0 + 4, 6)>(%jj) {
          affine.for %k = 0 to 6 {
            %c = affine.load %C[%i + %j] : memref<12xf32>
            %a = affine.load %A[%i, %k] : memref<7x6xf32>
            %b = affine.load %B[%k, %j] : memref<6x6xf32>
            %p = arith.mulf %a, %b fastmath<reassoc> : f32
            %s = arith.addf %c, %p fastmath<reassoc> : f32
            affine.store %s, %C[%i + %j] : memref<12xf32>
          }
        }
      }
    }
  }
  return
}

func.func @r1_rows(%A: memref<7x6xf32> {llvm.noalias}, %B: memref<6x6xf32> {llvm.noalias}, %C: memref<12xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 7 step 4 {
    affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 4, 7)>(%ii) {
      affine.for %j = 0 to 6 {
        affine.for %k = 0 to 6 {
          %c = affine.load %C[%i] : memref<12xf32>
          %a = affine.load %A[%i, %k] : memref<7x6xf32>
          %b = affine.load %B[%k, %j] : memref<6x6xf32>
          %p = arith.mulf %a, %b fastmath<reassoc> : f32
          %s = arith.addf %c, %p fastmath<reassoc> : f32
          affine.store %s, %C[%i] : memref<12xf32>
        }
      }
    }
  }
  return
}

func.func @r1_tileread(%A: memref<7x6xf32> {llvm.noalias}, %B: memref<6x6xf32> {llvm.noalias}, %C: memref<12xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 7 step 4 {
    affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 4, 7)>(%ii) {
      affine.for %jj = 0 to 6 step 4 {
        affine.for %j = affine_map<(d0) -> (d0)>(%jj) to min affine_map<(d0) -> (d0 + 4, 6)>(%jj) {
          affine.for %k = 0 to 6 {
            %c = affine.load %C[%i + %j] : memref<12xf32>
            %a = affine.load %A[%ii + %i - %ii, %k] : memref<7x6xf32>
            %b = affine.load %B[%k, %j] : memref<6x6xf32>
            %p = arith.mulf %a, %b fastmath<reassoc> : f32
            %s = arith.addf %c, %p fastmath<reassoc> : f32
            affine.store %s, %C[%i + %j] : memref<12xf32>
          }
        }
      }
    }
  }
  return
}

func.func @r1_empty(%A: memref<7x6xf32> {llvm.noalias}, %B: memref<6x6xf32> {llvm.noalias}, %C: memref<12xf32> {llvm.noalias}) {
  affine.for %ii = 0 to 12 step 4 {
    affine.for %i = affine_map<(d0) -> (d0)>(%ii) to min affine_map<(d0) -> (d0 + 4, 7)>(%ii) {
      affine.for %jj = 0 to 6 step 4 {
        affine.for %j = affine_map<(d0) -> (d0)>(%jj) to min affine_map<(d0) -> (d0 + 4, 6)>(%jj) {
          affine.for %k = 0 to 6 {
            %c = affine.load %C[%i + %j] : memref<12xf32>
            %a = affine.load %A[%i, %k] : memref<7x6xf32>
            %b = affine.load %B[%k, %j] : memref<6x6xf32>
            %p = arith.mulf %a, %b fastmath<reassoc> : f32
            %s = arith.addf %c, %p fastmath<reassoc> : f32
            affine.store %s, %C[%i + %j] : memref<12xf32>
          }
        }
      }
    }
  }
  return
}
