// REQUIRES: cfront-clang, gemm-opt
//
// A GEMM whose operand is no view of its array, through systolic-cc, on the software runtime
// model -- NOT the FPGA. gemm_plain is an ordinary GEMM, lowered by the closed forms of its
// record's views. gemm_perm reads A's rows in the order (5 i) mod 16 (the front end takes
// E % C: systolic-cfront --modulo-subscripts), which has no affine view: gemm-opt verifies
// the nest and proposes no closed form of that view (its record is VERIFIED_NOT_MAPPED for
// it), its systolic target hands the nest off to be lowered by tables, and the lowering reads
// the nest's own addresses into compile-time tables, gathers the operands and scatters C
// back. Inputs/records_tables.json is the records file systolic-cc writes for this file
// (PROGRAM.systolic/10-nest-records.json) when it runs gemm-opt itself; --nest-records reads
// it instead (Inputs/README.md).
//
// RUN: %systolic-cc --fp-reassociation --verify --explain --nest-records %S/Inputs/records_tables.json %s -o %t 2>&1 | FileCheck %s --check-prefix=PLAN
// PLAN-DAG: records_tables.c:[[#]]:1: note: 'gemm_perm' is offloaded: 5 systolic tile invocation(s)
// PLAN-DAG: records_tables.c:[[#]]:1: note: 'gemm_plain' is offloaded: 5 systolic tile invocation(s)
// RUN: %t 2> %t.err | FileCheck %s --check-prefix=OUT
// RUN: env SOFT_RUNTIME_MOCK_HARDWARE=1 %t 2> /dev/null | FileCheck %s --check-prefix=MOCK
// RUN: FileCheck %s --check-prefix=REMARKS --input-file=%t.systolic/20-remarks.txt
// RUN: FileCheck %s --check-prefix=HANDOFF --input-file=%t.systolic/15-handoff.txt
// RUN: FileCheck %s --check-prefix=VERIFY --input-file=%t.err
//
// The two GEMMs run their tiles (the model reports CPU); the host loop in main is no GEMM.
// OUT-DAG: [systolic-cc] CPU Executed: GEMM #1
// OUT-DAG: [systolic-cc] CPU Executed: GEMM #2
// OUT-NOT: GEMM #3
// OUT: gemm_perm mismatches: 0 of 128
// OUT: gemm_plain mismatches: 0 of 128
// MOCK-DAG: [systolic-cc] FPGA Executed: GEMM #1
// MOCK-DAG: [systolic-cc] FPGA Executed: GEMM #2
// MOCK: gemm_perm mismatches: 0 of 128
// REMARKS-DAG: remark: GEMM 16x8x12 of nest 0 of gemm_perm{{.*}} lowered from its record as 5 exact region(s) (tables: the nest's own addresses at its 1536 iterations
// REMARKS-DAG: remark: GEMM 16x8x12 of nest 0 of gemm_plain{{.*}} lowered from its record as 5 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic)
// HANDOFF:      nest 0 of gemm_perm__systolic_kernel: target systolic: accepted
// HANDOFF:      operands: tables of the nest's addresses (views without a closed form), within the lowering's record-table-budget
// HANDOFF:      nest 0 of gemm_plain__systolic_kernel: target systolic: accepted
// HANDOFF:      operands: the record's closed forms of the views
// VERIFY-COUNT-2: verified: 128 elements equal the CPU reference (bitwise)
// VERIFY-NOT: MISMATCH

/* C += A[(5 i) mod 16][k] * B[k][j].
   The row order (5 i) mod 16 has no affine view; gemm-opt's record verifies
   the nest, and the lowering reads its addresses into compile-time tables.
   gemm_plain is an ordinary GEMM. main checks both against a host loop. */
#include <stdio.h>

void gemm_perm(float A[restrict 16][12], float B[restrict 12][8],
               float C[restrict 16][8]) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j)
      for (int k = 0; k < 12; ++k)
        C[i][j] += A[(5 * i) % 16][k] * B[k][j];
}

void gemm_plain(float A[restrict 16][12], float B[restrict 12][8],
                float C[restrict 16][8]) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j)
      for (int k = 0; k < 12; ++k)
        C[i][j] += A[i][k] * B[k][j];
}

static float A[16][12], B[12][8], C1[16][8], C2[16][8], R1[16][8], R2[16][8];

int main(void) {
  /* small integers: every sum is exact in any order, so results are bitwise */
  for (int i = 0; i < 16; ++i)
    for (int k = 0; k < 12; ++k)
      A[i][k] = (float)((i * 7 + k * 3) % 9 - 4);
  for (int k = 0; k < 12; ++k)
    for (int j = 0; j < 8; ++j)
      B[k][j] = (float)((k * 5 + j * 11) % 7 - 3);
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j) {
      C1[i][j] = C2[i][j] = R1[i][j] = R2[i][j] = (float)(i - j);
    }
  gemm_perm(A, B, C1);
  gemm_plain(A, B, C2);
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j)
      for (int k = 0; k < 12; ++k) {
        /* one array read per product: the reference is no GEMM site */
        const float b = B[k][j];
        R1[i][j] += A[(5 * i) % 16][k] * b;
        R2[i][j] += A[i][k] * b;
      }
  int bad1 = 0, bad2 = 0;
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j) {
      bad1 += C1[i][j] != R1[i][j];
      bad2 += C2[i][j] != R2[i][j];
    }
  printf("gemm_perm mismatches: %d of 128\n", bad1);
  printf("gemm_plain mismatches: %d of 128\n", bad2);
  return bad1 || bad2;
}
