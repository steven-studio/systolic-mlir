// REQUIRES: cfront-clang
//
// systolic-cc --records-only: the backend alone. No recognizer of this project is run:
// the lowering is --systolic-lower-from-records in place of --affine-matmul-to-systolic,
// and a loop nest is offloaded only from its verified record (Inputs/records_only.json: what
// the recognizer outside this project says of this file's functions as the front end
// translates them: written by gemm-opt-mlir's generalized-gemm-nest-report, whose records
// `gemm-opt` writes as well; every pair of roots authorized, 64-bit index). The program
// behaves as the same file compiled by clang alone. Software runtime model (NOT the FPGA).
//
// RUN: %systolic-cc --fp-reassociation --verify --explain --records-only --nest-records %S/Inputs/records_only.json %s -o %t 2>&1 | FileCheck %s --check-prefix=PLAN
// PLAN: note: 'matmul' is offloaded: 10 systolic tile invocation(s) on the 1x8x8 + 3x4x4 fleet
// PLAN: note: 'product' is offloaded: {{[0-9]+}} systolic tile invocation(s)
// PLAN: note: 'may_alias' stays on the host
// PLAN: (2 function(s) offloaded, runtime: software model, NOT the FPGA
// RUN: %t > %t.out 2> %t.err
// RUN: FileCheck %s --check-prefix=VERIFY --input-file=%t.err
// VERIFY: matmul ({{.*}}): verified: 256 elements equal the CPU reference (bitwise)
// VERIFY: product ({{.*}}): verified: 240 elements equal the CPU reference (bitwise)
// RUN: %host-cc -std=c11 %s -o %t.cpu
// RUN: %t.cpu > %t.cpu.out
// RUN: grep -v '^\[systolic-cc\]' %t.out | diff %t.cpu.out -
//
// The one lowering there is reads records and runs no recognizer; why a nest stays is the
// lowering's own reason (here the alias gate: the arguments are not restrict).
// RUN: grep -c "systolic-lower-from-records=" %t.systolic/commands.txt | FileCheck %s --check-prefix=TWICE
// TWICE: 2
// RUN: not grep "affine-matmul-to-systolic" %t.systolic/commands.txt
// RUN: FileCheck %s --check-prefix=REMARKS --input-file=%t.systolic/20-remarks.txt
// REMARKS: remark: GEMM 16x16x16 of nest 0 of matmul__systolic_kernel lowered from its record as 10 exact region(s) (formulas:
// REMARKS: remark: GEMM not lowered from its record: nest 0 of may_alias__systolic_kernel: A may overlap C
//
// Without the option nothing changes: the legacy frontend's pass, as before.
// RUN: %systolic-cc --fp-reassociation --explain --no-generalized-gemm %s -o %t.legacy 2>&1 | FileCheck %s --check-prefix=LEGACY
// LEGACY: note: 'matmul' is offloaded: 10 systolic tile invocation(s)
// RUN: grep -c "affine-matmul-to-systolic=" %t.legacy.systolic/commands.txt | FileCheck %s --check-prefix=TWICE
// RUN: not grep "systolic-lower-from-records" %t.legacy.systolic/commands.txt
//
// Records are the mode's input. With none given and no tool to make them, the compile
// fails; and the mode cannot be combined with the option that reads no records.
// RUN: env PATH=/usr/bin:/bin SYSTOLIC_NEST_REPORT=%t.none not %systolic-cc --fp-reassociation --records-only %s -o %t.bad 2>&1 | FileCheck %s --check-prefix=NORECORDS
// NORECORDS: --records-only lowers from records alone, and there are none
// RUN: not %systolic-cc --records-only --no-generalized-gemm %s -o %t.bad 2>&1 | FileCheck %s --check-prefix=BAD
// BAD: --records-only lowers from records alone, and --no-generalized-gemm reads none

#include <stdio.h>

void matmul(float A[restrict 16][16], float B[restrict 16][16], float C[restrict 16][16]) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 16; ++j)
      for (int k = 0; k < 16; ++k)
        C[i][j] += A[i][k] * B[k][j];
}

// Loops k, i, j, sizes that do not divide the arrays, and K = 40 above the arrays' K.
void product(float A[restrict 20][40], float B[restrict 40][12], float C[restrict 20][12]) {
  for (int k = 0; k < 40; ++k)
    for (int i = 0; i < 20; ++i)
      for (int j = 0; j < 12; ++j)
        C[i][j] += A[i][k] * B[k][j];
}

// The same GEMM with arguments that may overlap: its record is verified under the
// separation the record assumed, and the lowering's own alias gate refuses it.
void may_alias(float A[16][16], float B[16][16], float C[16][16]) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 16; ++j)
      for (int k = 0; k < 16; ++k)
        C[i][j] += A[i][k] * B[k][j];
}

static float a[16][16], b[16][16], c[16][16], d[16][16];
static float p[20][40], q[40][12], r[20][12];

int main(void) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 16; ++j) {
      a[i][j] = (float)((i * 7 + j * 3) % 11) - 5.0f;
      b[i][j] = (float)((i * 5 + j * 2) % 13) - 6.0f;
    }
  for (int i = 0; i < 20; ++i)
    for (int k = 0; k < 40; ++k)
      p[i][k] = (float)((i + 3 * k) % 9) - 4.0f;
  for (int k = 0; k < 40; ++k)
    for (int j = 0; j < 12; ++j)
      q[k][j] = (float)((2 * k + j) % 7) - 3.0f;
  matmul(a, b, c);
  product(p, q, r);
  may_alias(a, b, d);
  float s = 0.0f, t = 0.0f, u = 0.0f;
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 16; ++j) {
      s += c[i][j] * (float)(i + 1);
      u += d[i][j] * (float)(j + 1);
    }
  for (int i = 0; i < 20; ++i)
    for (int j = 0; j < 12; ++j)
      t += r[i][j] * (float)(j + 1);
  printf("matmul %.1f product %.1f may_alias %.1f\n", s, t, u);
  return 0;
}
