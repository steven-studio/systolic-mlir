// REQUIRES: cfront-clang
//
// systolic-cc --records-only on nests whose operand runs backwards along a coordinate of the
// output: A flat at 12 (15 - i) + k, B flat at 8 k + (7 - j). An explicit view takes positive
// element strides, so the lowering counts I (or J) the other way in every operand, and C is
// then written through a view that runs backwards. The results are the loops', bit for bit.
// Inputs/records_only_reversed.json: the records of this file's functions, written by
// gemm-opt-mlir's generalized-gemm-nest-report. Software runtime model (NOT the FPGA).
//
// RUN: %systolic-cc --fp-reassociation --verify --explain --records-only --nest-records %S/Inputs/records_only_reversed.json %s -o %t 2>&1 | FileCheck %s --check-prefix=PLAN
// PLAN: note: 'backwards' is offloaded: 5 systolic tile invocation(s)
// PLAN: note: 'backwards_j' is offloaded: 5 systolic tile invocation(s)
// RUN: FileCheck %s --check-prefix=REMARKS --input-file=%t.systolic/20-remarks.txt
// REMARKS: remark: GEMM 16x8x12 of nest 0 of backwards__systolic_kernel lowered from its record as 5 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; I counted downward)
// REMARKS: remark: GEMM 16x8x12 of nest 0 of backwards_j__systolic_kernel lowered from its record as 5 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; J counted downward)
// RUN: %t > %t.out 2> %t.err
// RUN: FileCheck %s --check-prefix=VERIFY --input-file=%t.err
// VERIFY: backwards ({{.*}}): verified: 128 elements equal the CPU reference (bitwise)
// VERIFY: backwards_j ({{.*}}): verified: 128 elements equal the CPU reference (bitwise)
// RUN: %host-cc -std=c11 %s -o %t.cpu
// RUN: %t.cpu > %t.cpu.out
// RUN: grep -v '^\[systolic-cc\]' %t.out | diff %t.cpu.out -

#include <stdio.h>
/* A flat at 12 (15 - i) + k: a view that runs backwards along I. */
void backwards(float A[restrict 192], float B[restrict 12][8], float C[restrict 16][8]) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j)
      for (int k = 0; k < 12; ++k)
        C[i][j] += A[12 * (15 - i) + k] * B[k][j];
}
/* Backwards along J: B flat at 8 k + (7 - j). */
void backwards_j(float A[restrict 16][12], float B[restrict 96], float C[restrict 16][8]) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j)
      for (int k = 0; k < 12; ++k)
        C[i][j] += A[i][k] * B[8 * k + (7 - j)];
}
static float a[192], b[12][8], c[16][8], a2[16][12], b2[96], c2[16][8];
int main(void) {
  for (int i = 0; i < 192; ++i) a[i] = (float)((i * 7) % 23) - 11.0f;
  for (int k = 0; k < 12; ++k) for (int j = 0; j < 8; ++j) b[k][j] = (float)((k * 5 + j * 3) % 13) - 6.0f;
  for (int i = 0; i < 16; ++i) for (int k = 0; k < 12; ++k) a2[i][k] = (float)((i * 3 + k * 11) % 17) - 8.0f;
  for (int i = 0; i < 96; ++i) b2[i] = (float)((i * 5) % 19) - 9.0f;
  for (int i = 0; i < 16; ++i) for (int j = 0; j < 8; ++j) { c[i][j] = (float)(i - j); c2[i][j] = (float)(i + 2 * j); }
  backwards(a, b, c);
  backwards_j(a2, b2, c2);
  for (int i = 0; i < 16; ++i) { for (int j = 0; j < 8; ++j) printf("%.1f %.1f ", c[i][j], c2[i][j]); printf("\n"); }
  return 0;
}
