// handoff=FILE of --systolic-lower-from-records (Systolic/FrontendHandoff.h): the front end's
// own verdict on each nest, as `gemm-opt --target=systolic` writes it, read before the
// record. Two layers, and each can only refuse: a nest is lowered where the hand-off accepts
// it AND the lowering's own checks of its record pass. The input is nest_records.mlir with
// its records; Inputs/nest_records.handoff is what gemm-opt's systolic target says of them
// (from the repository's root: gemm-opt --target=systolic --index-bit-width=64
// --records=test/Systolic/Inputs/nest_records.json test/Systolic/nest_records.mlir): ten nests
// accepted, and the loop that zeroes the output of @initialized with no contract.

// The hand-off as gemm-opt wrote it. What it accepts and the lowering takes is lowered; what
// it accepts and the lowering refuses is still refused (@strict: the floating-point policy is
// the lowering's, and an `accepted` does not waive it); what it does not accept is left, with
// the front end's reason.
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%S/Inputs/nest_records.handoff report=true" -o %t.mlir 2>&1 | FileCheck %s --check-prefix=REMARK
// REMARK: remark: GEMM 16x8x12 of nest 0 of single lowered from its record as 5 exact region(s)
// REMARK: remark: GEMM not lowered from its record: nest 0 of strict: floating-point reassociation is not permitted
// REMARK: remark: GEMM 16x8x12 of nest 0 of shared lowered from its record as 5 exact region(s)
// REMARK: remark: GEMM 16x8x12 of nest 1 of shared lowered from its record as 5 exact region(s)
// REMARK: remark: GEMM 16x8x12 of nest 0 of stored lowered from its record as 5 exact region(s)
// REMARK: remark: GEMM 16x8x12 of nest 1 of stored lowered from its record as 5 exact region(s)
// REMARK: remark: GEMM 16x8x12 of nest 0 of reads lowered from its record as 5 exact region(s)
// REMARK: remark: GEMM 16x8x8 of nest 1 of reads lowered from its record as 5 exact region(s)
// REMARK: remark: GEMM not lowered from its record: nest 0 of initialized: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NO_GEMM: the nest has no multiply-accumulate site
// REMARK: remark: GEMM 16x8x12 of nest 1 of initialized lowered from its record as 5 exact region(s)
// REMARK: remark: GEMM 16x8x12 of nest 2 of initialized lowered from its record as 5 exact region(s)
// REMARK-NOT: remark:
// With it and without it the module is the same here: it refuses nothing the lowering takes.
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json" -o %t.without.mlir
// RUN: diff %t.mlir %t.without.mlir

// A nest the front end refuses is left, though its record is verified and the lowering would
// take it: the other nest of the function is lowered as before.
// RUN: sed "s/^nest 1 of shared: target systolic: accepted$/nest 1 of shared: target systolic: refused: two outputs may share a cell of C/; /^handoff: nest 1 of shared,/d; s/^\/\/ 10 accepted, 1 refused$/\/\/ 9 accepted, 2 refused/" %S/Inputs/nest_records.handoff > %t.refused.handoff
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%t.refused.handoff report=true" -o %t.refused.mlir 2>&1 | FileCheck %s --check-prefix=REFUSED
// REFUSED: remark: GEMM 16x8x12 of nest 0 of shared lowered from its record as 5 exact region(s)
// REFUSED: remark: GEMM not lowered from its record: nest 1 of shared: the front end (gemm-opt --target=systolic) did not hand the nest off: two outputs may share a cell of C
// RUN: FileCheck %s --check-prefix=REFUSEDIR --input-file=%t.refused.mlir
// REFUSEDIR-LABEL: func.func @shared
// REFUSEDIR-COUNT-5: systolic.matmul_tile
// REFUSEDIR-NOT: systolic.matmul_tile
// REFUSEDIR: affine.for
// REFUSEDIR: return

// A nest the hand-off has no verdict for is not accepted.
// RUN: sed "/^nest 0 of single: /d; /^handoff: nest 0 of single,/d; s/^\/\/ 10 accepted, 1 refused$/\/\/ 9 accepted, 1 refused/" %S/Inputs/nest_records.handoff > %t.silent.handoff
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%t.silent.handoff report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=SILENT
// SILENT: remark: GEMM not lowered from its record: nest 0 of single: the front end (gemm-opt --target=systolic) did not hand the nest off: the hand-off has no verdict for it
// SILENT: remark: GEMM 16x8x12 of nest 0 of shared lowered from its record

// An `accepted` is of the nest its contract was made for: with the binding of another text,
// it accepts nothing here. (The hand-off of a function as it was before an edit.)
// RUN: sed "s/^handoff: nest 0 of single, binding sha256 .*/handoff: nest 0 of single, binding sha256 0000000000000000000000000000000000000000000000000000000000000000/" %S/Inputs/nest_records.handoff > %t.stale.handoff
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%t.stale.handoff report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=STALE
// STALE: remark: GEMM not lowered from its record: nest 0 of single: the front end (gemm-opt --target=systolic) did not hand the nest off: the nest it accepts is another version of this one
// STALE: remark: GEMM 16x8x12 of nest 0 of shared lowered from its record
// And the same when the nest itself changed after the hand-off was made (one bound): every
// `accepted` is of a binding that is no longer the nest's, and nothing is lowered.
// RUN: sed "s/0 to 16/0 to 15/" %S/nest_records.mlir > %t.edited.mlir
// RUN: systolic-opt %t.edited.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%S/Inputs/nest_records.handoff" -o %t.edited.out.mlir
// RUN: not grep "systolic.matmul_tile" %t.edited.out.mlir

// Contracts made at another index width accept nothing.
// RUN: sed "s/ at a 64-bit index$/ at a 32-bit index/" %S/Inputs/nest_records.handoff > %t.width.handoff
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%t.width.handoff report=true" -o %t.width.mlir 2>&1 | FileCheck %s --check-prefix=WIDTH
// WIDTH: remark: GEMM not lowered from its record: nest 0 of single: the front end (gemm-opt --target=systolic) did not hand the nest off: its contracts are made at a 32-bit index, and this module's index is 64 bits wide
// RUN: not grep "systolic.matmul_tile" %t.width.mlir

// What is no hand-off of the systolic target is an error, never read as far as it goes: no
// file, a file cut short (no last line), a count that is not the number of accepted nests in
// it, the report of another target, an `accepted` without its binding, two verdicts for one
// nest.
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%t.none.handoff" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NOFILE
// NOFILE: error: systolic-lower-from-records: handoff: {{.*}}none.handoff: cannot be read
// RUN: grep -v "^// 10 accepted" %S/Inputs/nest_records.handoff > %t.cut.handoff
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%t.cut.handoff" -o /dev/null 2>&1 | FileCheck %s --check-prefix=CUT
// CUT: error: systolic-lower-from-records: handoff: {{.*}}cut.handoff: the hand-off is cut short
// RUN: sed "s/^\/\/ 10 accepted, 1 refused$/\/\/ 11 accepted, 0 refused/" %S/Inputs/nest_records.handoff > %t.count.handoff
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%t.count.handoff" -o /dev/null 2>&1 | FileCheck %s --check-prefix=COUNT
// COUNT: error: systolic-lower-from-records: handoff: {{.*}}count.handoff: the hand-off says that 11 nest(s) are accepted, and 10 are in it
// RUN: sed "s/target systolic/target abstract/" %S/Inputs/nest_records.handoff > %t.other.handoff
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%t.other.handoff" -o /dev/null 2>&1 | FileCheck %s --check-prefix=OTHER
// OTHER: error: systolic-lower-from-records: handoff: {{.*}}other.handoff: no hand-off of gemm-opt's systolic target
// RUN: grep -v "^handoff: nest 0 of single," %S/Inputs/nest_records.handoff > %t.unbound.handoff
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%t.unbound.handoff" -o /dev/null 2>&1 | FileCheck %s --check-prefix=UNBOUND
// UNBOUND: error: systolic-lower-from-records: handoff: {{.*}}unbound.handoff: line 2 accepts nest 0 of single, and the line after it does not name that nest's binding
// RUN: sed "s/^nest 0 of strict: target systolic: accepted$/nest 0 of single: target systolic: refused: for a test/; /^handoff: nest 0 of strict,/d" %S/Inputs/nest_records.handoff > %t.twice.handoff
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%t.twice.handoff" -o /dev/null 2>&1 | FileCheck %s --check-prefix=TWICE
// TWICE: error: systolic-lower-from-records: handoff: {{.*}}twice.handoff: nest 0 of single has two verdicts
// A records file is no hand-off.
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records.json handoff=%S/Inputs/nest_records.json" -o /dev/null 2>&1 | FileCheck %s --check-prefix=RECORDS
// RECORDS: error: systolic-lower-from-records: handoff: {{.*}}nest_records.json: no hand-off of gemm-opt's systolic target
