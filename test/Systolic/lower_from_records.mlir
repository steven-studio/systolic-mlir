// --systolic-lower-from-records (Systolic/RecordDrivenLowering.h): the backend's own pass.
// Every loop nest is lowered from its verified record in nest-records and from nothing else:
// no recognizer of this project is run, and the pass is registered by the backend's library,
// which links without the legacy frontend (backend_link.mlir, backend_layering.mlir). The
// inputs are the records mode's tests and their records, read as they are.

// Every nest of nest_records_driven.mlir with a verified record is lowered, by the record's
// formulas or by tables. That includes nest 0 of @mixed, an affine.for nest that
// --affine-matmul-to-systolic lowers through its own recognizer (stage 2, "affine GEMM ...
// lowered as"): here it is lowered from its record like every other. The floating-point
// policy still refuses @strict.
// RUN: systolic-opt %S/nest_records_driven.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records_driven.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=DRIVEN
// DRIVEN-NOT: affine GEMM
// DRIVEN-NOT: nest record agrees
// DRIVEN: remark: GEMM 16x8x12 of nest 0 of formulas lowered from its record as 5 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic)
// DRIVEN: remark: GEMM 16x8x12 of nest 0 of tables_flat lowered from its record as 5 exact region(s) (tables:
// DRIVEN: remark: GEMM 16x8x12 of nest 0 of mixed lowered from its record as 5 exact region(s) (formulas:
// DRIVEN: remark: GEMM 16x8x12 of nest 1 of mixed lowered from its record as 5 exact region(s) (formulas:
// DRIVEN: remark: GEMM not lowered from its record: nest 0 of strict: floating-point reassociation is not permitted
// DRIVEN: remark: GEMM 16x8x12 of nest 0 of tables_affine_mod lowered from its record as 5 exact region(s) (tables:
// DRIVEN-NOT: affine GEMM

// Where the records mode lowers every nest from its record (no nest of these inputs is one
// its recognizer takes), the two passes write the same module, operation for operation: the
// lowering is one piece of code, called by both.
// RUN: systolic-opt %S/nest_records_while.mlir --systolic-declare-fpga-fleet --affine-matmul-to-systolic="nest-records=%S/Inputs/nest_records_while.json record-driven=true" -o %t.while.old.mlir
// RUN: systolic-opt %S/nest_records_while.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records_while.json" -o %t.while.new.mlir
// RUN: diff %t.while.old.mlir %t.while.new.mlir
// RUN: grep -c "systolic.matmul_tile" %t.while.new.mlir | FileCheck %s --check-prefix=WHILE
// WHILE: 130
// RUN: systolic-opt %S/nest_records_carried_tables.mlir --systolic-declare-fpga-fleet --affine-matmul-to-systolic="nest-records=%S/Inputs/nest_records_carried_tables.json record-driven=true" -o %t.tables.old.mlir
// RUN: systolic-opt %S/nest_records_carried_tables.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records_carried_tables.json" -o %t.tables.new.mlir
// RUN: diff %t.tables.old.mlir %t.tables.new.mlir
// And on the stage 2 test, whose nests the recognizer takes and lowers itself: lowered from
// their records instead, the module is the same.
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --affine-matmul-to-systolic="nest-records=%S/Inputs/nest_records.json" -o %t.dense.old.mlir
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json" -o %t.dense.new.mlir
// RUN: diff %t.dense.old.mlir %t.dense.new.mlir

// A record is used only for the nest it is about, and only when it is verified. What is
// refused is refused in the record's or the nest's own words, and the nest is left as it is.
// RUN: systolic-opt %S/nest_records_belts.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records_belts.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=BELTS
// A batched GEMM, not mapped only for its batch coordinate, is lowered inside its batch loop
// (lower_from_records_batched.mlir).
// BELTS: remark: GEMM 16x8x12 of nest 0 of batched lowered from its record as 5 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic){{.*}}, batched: 2 batch iteration(s) of 1 batch loop(s)
// BELTS: remark: GEMM not lowered from its record: nest 0 of assigned: the record's status is NO_GEMM
// BELTS: remark: GEMM not lowered from its record: nest 0 of twoloops: the record's status is VERIFIED_NOT_MAPPED
// BELTS: remark: GEMM not lowered from its record: nest 0 of stepped: the record's status is VERIFIED_NOT_MAPPED
// The records mode refuses these two at stage 2, because its recognizer names the coordinate
// I otherwise than the record does (I = i + 1, I = 2 i). With no recognizer to disagree with,
// the record's views are compared with the nest's own index arithmetic, and they are it.
// BELTS: remark: GEMM 16x8x12 of nest 0 of offset lowered from its record as 5 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic)
// BELTS: remark: GEMM 16x8x12 of nest 0 of doubled lowered from its record as 5 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic)
// BELTS: remark: GEMM not lowered from its record: nest 0 of symbolic: the record's status is NOT_VERIFIED

// The input changed since the records were made (one bound): no binding is the record's,
// nothing is lowered, and nothing is written but the loops.
// RUN: sed "s/0 to 16/0 to 15/" %S/nest_records.mlir > %t.stale.mlir
// RUN: systolic-opt %t.stale.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json report=true" -o %t.stale.out.mlir 2>&1 | FileCheck %s --check-prefix=STALE
// STALE: remark: GEMM not lowered from its record: nest 0 of single: the record's binding is not this nest's: the record is about another version of the nest, or another nest
// RUN: not grep "systolic.matmul_tile" %t.stale.out.mlir

// The pass is the first step of the FPGA pipeline as the records mode is.
// RUN: systolic-opt %S/nest_records_driven.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records_driven.json" --lower-systolic-matmul-tile-to-fpga=async=true | FileCheck %s --check-prefix=ASYNC
// ASYNC-LABEL: func.func @formulas
// ASYNC: llvm.call @fpga_gemm_begin
// ASYNC-COUNT-5: llvm.call @fpga_tile_submit
// ASYNC: llvm.call @fpga_gemm_wait

// The file of records is the pass's input: without one, or with one that is no file of
// records, the pass fails.
// RUN: not systolic-opt %S/nest_records_driven.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records -o /dev/null 2>&1 | FileCheck %s --check-prefix=NONE
// NONE: error: systolic-lower-from-records: nest-records names the file of records, and none is given
// RUN: not systolic-opt %S/nest_records_driven.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.missing.json" -o /dev/null 2>&1 | FileCheck %s --check-prefix=MISSING
// MISSING: error: systolic-lower-from-records: nest-records: cannot read
