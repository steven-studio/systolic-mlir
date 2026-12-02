// Records that must not let a lowering go ahead (Systolic/NestRecordChecks.h, and the
// comparison of a record with its nest in Systolic/NestRecordLowering.h).
// The input is nest_records.mlir, whose nests all lower with Inputs/nest_records.json.
// Each case below reads that file with one field edited (Inputs/edit_nest_records.py), or a
// record the recognizer wrote of another input or with other options: every refusal names
// the nest and says what does not hold, and the nest stays as it is.
//
// A record of an older version of @single, before its accumulation was marked reassoc.
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records_stale.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=STALE
// STALE: remark: GEMM not lowered from its record: nest 0 of single: the record's binding is not this nest's: the record is about another version of the nest, or another nest
// STALE: remark: GEMM not lowered from its record: nest 0 of strict: no record of function strict
// The nest stays where it was; nothing else in the function changes.
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records_stale.json" | FileCheck %s --check-prefix=KEPT
// KEPT-LABEL: func.func @single
// KEPT-NOT: systolic.matmul_tile
// KEPT: affine.for
// KEPT: arith.addf %{{.*}}, %{{.*}} fastmath<reassoc> : f32
// KEPT-LABEL: func.func @strict
//
// The record of @single made with no pair of roots authorized: A and B may overlap C, so the
// research tool verifies nothing. Without records the lowering takes them apart by C's
// llvm.noalias and lowers the nest; with this record it does not.
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records_unauthorized.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=UNAUTHORIZED
// UNAUTHORIZED: nest 0 of single: the record's status is NOT_VERIFIED: the ordered fold is not verified
// The record of @single made at a 16-bit index, for a program whose index has 64 bits.
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%S/Inputs/nest_records_width16.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=WIDTH
// WIDTH: nest 0 of single: the record's claims are about index values of 16 bits, and this program's index has 64
//
// The second nest of @shared has no record: it stays, and the first one is lowered.
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json missing-nest > %t.missing-nest.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.missing-nest.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NONEST
// NONEST: remark: GEMM 16x8x12 of nest 0 of shared lowered from its record as 5 exact region(s)
// NONEST: remark: GEMM not lowered from its record: nest 1 of shared: the function's records have no record of this nest
//
// One field of @single's record edited.
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json extent > %t.extent.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.extent.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=EXTENT
// EXTENT: remark: GEMM not lowered from its record: nest 0 of single: the record's M is 15 and the loop of I runs 16 times
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json level > %t.level.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.level.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=LEVEL
// LEVEL: remark: GEMM not lowered from its record: nest 0 of single: level 0 of the record is not loop 0 of the nest: axis, direction or bounds differ
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json axes > %t.axes.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.axes.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=AXES
// AXES: remark: GEMM not lowered from its record: nest 0 of single: the record's axis I is not on level 0
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json view > %t.view.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.view.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=VIEW
// VIEW: remark: GEMM not lowered from its record: nest 0 of single: dimension 0 of the record's view of A is not the nest's index: 1 * loop 0 + 0
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json root > %t.root.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.root.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=ROOT
// ROOT: remark: GEMM not lowered from its record: nest 0 of single: the record's A and B are not the roots the product reads
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json flags > %t.flags.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.flags.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=FLAGS
// FLAGS: remark: GEMM not lowered from its record: nest 0 of single: the record's flags are not the nest's
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json flag-number > %t.flag-number.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.flag-number.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=FLAGNUMBER
// FLAGNUMBER: remark: GEMM not lowered from its record: nest 0 of single: the record is incomplete: a flag is no string
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json source-flag > %t.source-flag.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.source-flag.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=SOURCEFLAG
// SOURCEFLAG: remark: GEMM not lowered from its record: nest 0 of single: the record's `reassociation.source_flag_reassoc` is not the nest's flag
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json accumulator > %t.accumulator.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.accumulator.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=ACCUMULATOR
// ACCUMULATOR: remark: GEMM not lowered from its record: nest 0 of single: the record's addition takes the accumulator on the other side
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json element > %t.element.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.element.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=ELEMENT
// ELEMENT: remark: GEMM not lowered from its record: nest 0 of single: the record's element type is f64 and the nest's is f32
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json incomplete > %t.incomplete.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.incomplete.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=INCOMPLETE
// INCOMPLETE: remark: GEMM not lowered from its record: nest 0 of single: the record is incomplete: `gemm.views` is no object
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json authorizes > %t.authorizes.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.authorizes.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=AUTHORIZES
// AUTHORIZES: remark: GEMM not lowered from its record: nest 0 of single: the record claims to authorize a lowering, and no record this pass reads does
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json status > %t.status.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.status.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=STATUS
// A status that is VERIFIED but for the closed form of a view is the one status besides
// VERIFIED that a lowering goes ahead with, and not by the record's formulas: the nest's own
// addresses are read into tables, and nothing of the record's view of A is used.
// STATUS: remark: GEMM 16x8x12 of nest 0 of single lowered from its record as 5 exact region(s) (tables: the nest's own addresses at its 1536 iterations
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json scope > %t.scope.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.scope.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=SCOPE
// SCOPE: remark: GEMM not lowered from its record: nest 0 of single: the record's claims hold for a range of arguments only, and the lowering is for every value
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json separation > %t.separation.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.separation.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=SEPARATION
// SEPARATION: remark: GEMM not lowered from its record: nest 0 of single: the record assumes roots 0 and 1 apart, and the lowering checks only A and B against C
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json proof > %t.proof.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.proof.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=PROOF
// PROOF: remark: GEMM not lowered from its record: nest 0 of single: the record proves two roots apart by an allocation, and both are arguments here
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json theorem13 > %t.theorem13.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.theorem13.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=THEOREM
// THEOREM: remark: GEMM not lowered from its record: nest 0 of single: the record's Theorem 13 is VERIFIED at SCOPE_ENUMERATED, logical tier SYMBOLIC, and a record is read only when all three are VERIFIED at SYMBOLIC
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json frame > %t.frame.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.frame.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=FRAME
// FRAME: remark: GEMM not lowered from its record: nest 0 of single: the record says the nest writes memory outside the multiply-accumulate
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json roots > %t.roots.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.roots.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=ROOTS
// ROOTS: remark: GEMM not lowered from its record: nest 0 of single: root 2 of the record's function is not root 2 of single: the record is about another version of the function
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json missing-function > %t.missing-function.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.missing-function.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NOFUNCTION
// NOFUNCTION: remark: GEMM not lowered from its record: nest 0 of single: no record of function single
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json scheme > %t.scheme.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.scheme.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=SCHEME
// SCHEME: remark: GEMM not lowered from its record: nest 0 of single: the record's binding is of the scheme another-binding/1, and this pass computes generalized-gemm-nest-binding/1
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json fold > %t.fold.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.fold.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=FOLD
// FOLD: remark: GEMM not lowered from its record: nest 0 of single: the record does not verify the ordered fold
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json refusals > %t.refusals.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.refusals.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=REFUSALS
// REFUSALS: remark: GEMM not lowered from its record: nest 0 of single: the record has refusals
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json box > %t.box.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.box.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=BOX
// BOX: remark: GEMM not lowered from its record: nest 0 of single: the record's domain is no box
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json extra-level > %t.extra-level.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.extra-level.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=EXTRALEVEL
// EXTRALEVEL: remark: GEMM not lowered from its record: nest 0 of single: the record has 4 levels, and the band 3 loops
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json unproved > %t.unproved.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.unproved.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=UNPROVED
// UNPROVED: remark: GEMM not lowered from its record: nest 0 of single: the record does not prove the view of A
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json extra-dimension > %t.extra-dimension.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.extra-dimension.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=EXTRADIMENSION
// EXTRADIMENSION: remark: GEMM not lowered from its record: nest 0 of single: the record's view of A has 3 dimensions
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json reduction > %t.reduction.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.reduction.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=REDUCTION
// REDUCTION: remark: GEMM not lowered from its record: nest 0 of single: the record's update is not one site of fadd over fmul
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json kind > %t.kind.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.kind.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=KIND
// KIND: remark: GEMM not lowered from its record: nest 0 of single: the record rests on a separation it does not know (witness)
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json extra-root > %t.extra-root.json
// RUN: systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.extra-root.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=EXTRAROOT
// EXTRAROOT: remark: GEMM not lowered from its record: nest 0 of single: the record's function has 4 roots and single has 3: the record is about another version of the function
//
// What is no file of records is an error.
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json schema > %t.schema.json
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.schema.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=SCHEMA
// SCHEMA: error: systolic-lower-from-records: nest-records: {{.*}}: a function object is not of the format generalized-gemm-nest/2 (it is generalized-gemm-nest/1)
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json duplicate > %t.duplicate.json
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.duplicate.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=DUPLICATE
// DUPLICATE: error: systolic-lower-from-records: nest-records: {{.*}}: two function objects for single
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json nonumber > %t.nonumber.json
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.nonumber.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NONUMBER
// NONUMBER: error: systolic-lower-from-records: nest-records: {{.*}}: a nest of single has no number
// RUN: %python %S/Inputs/edit_nest_records.py %S/Inputs/nest_records.json twice > %t.twice.json
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.twice.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=TWICE
// TWICE: error: systolic-lower-from-records: nest-records: {{.*}}: two records of nest 0 of single
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.none.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=NOFILE
// NOFILE: error: systolic-lower-from-records: nest-records: cannot read {{.*}}none.json
// RUN: echo 'not json' > %t.garbage.json
// RUN: not systolic-opt %S/nest_records.mlir --systolic-declare-fpga-fleet --systolic-lower-from-records="nest-records=%t.garbage.json report=true" -o /dev/null 2>&1 | FileCheck %s --check-prefix=GARBAGE
// GARBAGE: error: systolic-lower-from-records: nest-records: {{.*}}garbage.json is no JSON
