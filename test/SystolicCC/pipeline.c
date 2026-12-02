// REQUIRES: cfront-clang, gemm-opt
//
// The one pipeline of systolic-cc, with nothing made beforehand: the C front end, then
// gemm-opt (of gemm-opt-mlir, run as an executable) for the records of the program's loop
// nests and for their hand-off, then the lowering from them, the FPGA lowering, the LLVM
// tools and the host compile. No recognizer of this project runs, for it has none; and no
// step is Python. The program has one small GEMM (4 x 6 x 3), so that the analysis gemm-opt
// runs here, with its solver, stays short; the other driver tests read records made
// beforehand and run gemm-opt for the hand-off alone. Software runtime model (NOT the FPGA).
//
// RUN: %systolic-cc --fp-reassociation --verify --explain %s -o %t 2>&1 | FileCheck %s --check-prefix=PLAN
// PLAN: note: 'small' is offloaded: {{[0-9]+}} systolic tile invocation(s) on the 1x8x8 + 3x4x4 fleet
// PLAN: (1 function(s) offloaded, runtime: software model, NOT the FPGA
//
// The steps, in the order they ran (commands.txt): gemm-opt once per translated function for
// its record, once for the hand-off of all of them; then the lowering, which reads both.
// RUN: FileCheck %s --check-prefix=STEPS --input-file=%t.systolic/commands.txt
// STEPS:      systolic-cfront --clang
// STEPS-NEXT: gemm-opt {{.*}}10-frontend.mlir --function=small__systolic_kernel --index-bit-width=64
// STEPS-NEXT: gemm-opt --target=systolic --records={{.*}}10-nest-records.json --index-bit-width=64 {{.*}}10-frontend.mlir -o {{.*}}15-handoff.txt
// STEPS-NEXT: systolic-opt {{.*}}--systolic-lower-from-records=cost-model=v2 nest-records={{.*}}10-nest-records.json handoff={{.*}}15-handoff.txt report=true
// STEPS-NEXT: systolic-cfront --clang
// STEPS-NEXT: systolic-opt {{.*}}--systolic-lower-from-records=cost-model=v2 nest-records={{.*}}10-nest-records.json handoff={{.*}}15-handoff.txt'
// STEPS-NEXT: systolic-opt {{.*}}--lower-systolic-matmul-tile-to-fpga
// STEPS-NEXT: systolic-opt --systolic-runtime-to-llvm
// STEPS-NEXT: mlir-translate --mlir-to-llvmir
// STEPS-NEXT: llc
// No step is Python, and none is a pass of the removed legacy frontend.
// RUN: not grep -i -E "python|\.py( |$)" %t.systolic/commands.txt
// RUN: not grep -E "affine-matmul|generalized-fallback|nest-report" %t.systolic/commands.txt
//
// What gemm-opt wrote: the record of the function (the interchange format), and the verdict
// of its nest.
// RUN: grep -c "generalized-gemm-nest/2" %t.systolic/10-nest-records.json | FileCheck %s --check-prefix=RECORDS
// RECORDS: 1
// RUN: FileCheck %s --check-prefix=HANDOFF --input-file=%t.systolic/15-handoff.txt
// HANDOFF:      // gemm-opt: target systolic on {{.*}}10-nest-records.json at a 64-bit index
// HANDOFF-NEXT: nest 0 of small__systolic_kernel: target systolic: accepted
// HANDOFF:      extents: M 4, N 6, K 3
// HANDOFF:      // 1 accepted, 0 refused
// RUN: FileCheck %s --check-prefix=REMARKS --input-file=%t.systolic/20-remarks.txt
// REMARKS: remark: GEMM 4x6x3 of nest 0 of small__systolic_kernel lowered from its record as {{[0-9]+}} exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic)
//
// The program: the offloaded function equals the function as written, and the program prints
// what the same file compiled by clang alone prints.
// RUN: %t > %t.out 2> %t.err
// RUN: FileCheck %s --check-prefix=VERIFY --input-file=%t.err
// VERIFY: small ({{.*}}): verified: 24 elements equal the CPU reference (bitwise)
// RUN: %host-cc -std=c11 %s -o %t.cpu
// RUN: %t.cpu > %t.cpu.out
// RUN: grep -v '^\[systolic-cc\]' %t.out | diff %t.cpu.out -
//
// Without the permission to reassociate the sums, the same nest has a verified record (of
// its own text: the front end marks nothing reassoc) and gemm-opt's systolic target hands it
// off, and the lowering leaves it: the floating-point policy is the lowering's, and an
// `accepted` does not waive it. The program then runs as written.
// RUN: %systolic-cc --verify --explain %s -o %t.strict 2>&1 | FileCheck %s --check-prefix=STRICT
// STRICT: note: 'small' stays on the host: its GEMM is offloaded only with permission to reassociate floating-point sums (--fp-reassociation) (line {{[0-9]+}}: nest 0 of small__systolic_kernel: floating-point reassociation is not permitted
// STRICT: (0 function(s) offloaded
// RUN: FileCheck %s --check-prefix=STRICT-HANDOFF --input-file=%t.strict.systolic/15-handoff.txt
// STRICT-HANDOFF: nest 0 of small__systolic_kernel: target systolic: accepted
// RUN: %t.strict > %t.strict.out
// RUN: grep -v '^\[systolic-cc\]' %t.strict.out | diff %t.cpu.out -

#include <stdio.h>

void small(float A[restrict 4][3], float B[restrict 3][6], float C[restrict 4][6]) {
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 6; ++j)
      for (int k = 0; k < 3; ++k)
        C[i][j] += A[i][k] * B[k][j];
}

int main(void) {
  static float A[4][3], B[3][6], C[4][6];
  for (int i = 0; i < 4; ++i)
    for (int k = 0; k < 3; ++k)
      A[i][k] = (float)(i - 2 * k);
  for (int k = 0; k < 3; ++k)
    for (int j = 0; j < 6; ++j)
      B[k][j] = (float)(3 * k + j - 4);
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 6; ++j)
      C[i][j] = (float)(i + j);
  small(A, B, C);
  double sum = 0;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 6; ++j)
      sum += C[i][j];
  printf("checksum %.1f\n", sum);
  return 0;
}
