// --systolic-lower-from-records (Systolic/RecordDrivenLowering.h): the one pass that lowers a
// loop nest's GEMM. Every loop nest is lowered from its verified record in nest-records and
// from nothing else: this project has no recognizer, and the records are gemm-opt's
// (gemm-opt-mlir). What is lowered how is in the tests of each kind of nest
// (nest_records*.mlir, lower_from_records_*.mlir); here is the pass by itself: what it does
// with a nest whose record is of another text, where it stands in the FPGA pipeline, and how
// it fails without its input.

// The nests of nest_records_while.mlir, written with scf.while: 26 GEMMs are lowered, five
// tiles each, and one is left by the floating-point policy.
// RUN: systolic-opt %S/nest_records_while.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records_while.json" -o %t.while.mlir
// RUN: grep -c "systolic.matmul_tile" %t.while.mlir | FileCheck %s --check-prefix=WHILE
// WHILE: 130

// The input changed since the records were made (one bound): no binding is the record's,
// nothing is lowered, and nothing is written but the loops.
// RUN: sed "s/0 to 16/0 to 15/" %S/nest_records.mlir > %t.stale.mlir
// RUN: systolic-opt %t.stale.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json report=true" -o %t.stale.out.mlir 2>&1 | FileCheck %s --check-prefix=STALE
// STALE: remark: GEMM not lowered from its record: nest 0 of single: the record's binding is not this nest's: the record is about another version of the nest, or another nest
// RUN: not grep "systolic.matmul_tile" %t.stale.out.mlir

// The pass is the first step of the FPGA pipeline.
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
