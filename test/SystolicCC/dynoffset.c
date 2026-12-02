// REQUIRES: cfront-clang, gemm-opt
//
// Refusal only. GEMMs whose output (and inputs) are views placed by the
// function's integer parameters -- dynamic offsets: C[r0 + i][c0 + j] +=
// A[r0 + i][k] * B[k][c0 + j]. Where a view begins is known only when the
// function is called. gemm-opt verifies nothing of such a nest: its record is
// NOT_VERIFIED (the search finds no candidate: no sampled point has events for
// the group), so its systolic target makes no contract of it and hands nothing
// off, and the lowering leaves every nest it was not handed. Two layers, and
// each can only refuse: no function of this file is offloaded, by either
// submission mode. (The legacy frontend this project had offloaded four of
// them; that it is not done here is a known gap of the records, not an error.)
//
// What is checked is that the refusal is safe: every function stays as
// written, compiled by clang; no kernel and no shim is made; every GEMM runs
// on the CPU and says so, even when the software runtime model claims to be
// the FPGA (SOFT_RUNTIME_MOCK_HARDWARE=1: an offloaded GEMM would then report
// "FPGA Executed"); and the program prints what the same file compiled by
// clang alone prints. With --verify there is nothing to compare, and no
// mismatch. Software runtime model (NOT the FPGA).
//
// The records are Inputs/dynoffset.json, as gemm-opt writes them of this file
// (Inputs/README.md).
//
// Nothing is left of an earlier compile into the same directories.
// RUN: rm -rf %t.systolic %t.a.systolic %t.v.systolic
// RUN: %systolic-cc --nest-records %S/Inputs/dynoffset.json --fp-reassociation --verify --explain %s -o %t 2>&1 | FileCheck %s --check-prefix=PLAN
// RUN: FileCheck %s --check-prefix=HANDOFF --input-file=%t.systolic/15-handoff.txt
// RUN: FileCheck %s --check-prefix=REMARKS --input-file=%t.systolic/20-remarks.txt
// RUN: not grep "systolic.matmul_tile" %t.systolic/20-systolic.mlir
// RUN: not ls %t.systolic/30-kernels.mlir %t.systolic/70-kernels.o %t.systolic/85-shim.c
// RUN: %t > %t.out 2> %t.err
// RUN: %host-cc -std=c11 %s -o %t.cpu
// RUN: %t.cpu > %t.cpu.out
// RUN: grep -v '^\[systolic-cc\]' %t.out | diff %t.cpu.out -
// RUN: FileCheck %s --check-prefix=CPU --input-file=%t.out
// RUN: not grep -E "verified:|MISMATCH" %t.err
// RUN: env SOFT_RUNTIME_MOCK_HARDWARE=1 %t > %t.mock 2> %t.mock.err
// RUN: grep -v '^\[systolic-cc\]' %t.mock | diff %t.cpu.out -
// RUN: FileCheck %s --check-prefix=CPU --input-file=%t.mock
// RUN: not grep -E "verified:|MISMATCH" %t.mock.err
//
// The same with the asynchronous submission.
// RUN: %systolic-cc --nest-records %S/Inputs/dynoffset.json --submission async --fp-reassociation --verify --explain %s -o %t.a 2>&1 | FileCheck %s --check-prefix=PLAN
// RUN: not ls %t.a.systolic/70-kernels.o
// RUN: env SOFT_RUNTIME_MOCK_HARDWARE=1 %t.a > %t.a.out 2> %t.a.err
// RUN: grep -v '^\[systolic-cc\]' %t.a.out | diff %t.cpu.out -
// RUN: FileCheck %s --check-prefix=CPU --input-file=%t.a.out
// RUN: not grep -E "verified:|MISMATCH" %t.a.err

#include <stdio.h>

// A row offset on C: 8 rows at r0 of a 32-row array; A whole, B whole.
void gemm_rowoff(float A[restrict 8][16], float B[restrict 16][16],
                 float C[restrict 32][16], int r0) {
  for (int i = 0; i < 8; ++i)
    for (int j = 0; j < 16; ++j)
      for (int k = 0; k < 16; ++k)
        C[r0 + i][j] += A[i][k] * B[k][j];
}

// Row and column offsets on C, a row offset on A, a column offset on B, a
// constant offset on top of the rows, K = 40 folded (16 + 16 + 8), edge
// tiles (12x12): twelve rows at r0 + 1 and twelve columns at c0 of a 32x32
// output. (The row coordinate -- the loop part -- is i + 1 for A and C
// alike: the recognizer's logical coordinates are shared by the operands;
// only the symbol terms are per operand.)
void gemm_block(float A[restrict 32][40], float B[restrict 40][32],
                float C[restrict 32][32], int r0, int c0) {
  for (int i = 0; i < 12; ++i)
    for (int j = 0; j < 12; ++j)
      for (int k = 0; k < 40; ++k)
        C[r0 + 1 + i][c0 + j] += A[r0 + 1 + i][k] * B[k][c0 + j];
}

// An access stride with a run-time offset: every other row of C (and of
// A, the shared row coordinate).
void gemm_stride(float A[restrict 16][8], float B[restrict 8][8],
                 float C[restrict 32][8], int r0) {
  for (int i = 0; i < 8; ++i)
    for (int j = 0; j < 8; ++j)
      for (int k = 0; k < 8; ++k)
        C[2 * i + r0][j] += A[2 * i][k] * B[k][j];
}

// Two GEMMs in one function on two offset views of C. (The front end
// writes each nest's result back right after it, so the second is opened
// after the first is waited for; views at run-time offsets of one buffer
// are ordered by the lowering as well.)
void gemm_two(float A[restrict 8][16], float B[restrict 16][16],
              float C[restrict 32][16], int r0, int r1) {
  for (int i = 0; i < 8; ++i)
    for (int j = 0; j < 16; ++j)
      for (int k = 0; k < 16; ++k)
        C[r0 + i][j] += A[i][k] * B[k][j];
  for (int i = 0; i < 8; ++i)
    for (int j = 0; j < 16; ++j)
      for (int k = 0; k < 16; ++k)
        C[r1 + i][j] += A[i][k] * B[k][j];
}

// The input and the output are views of one array: not provably disjoint,
// whatever the offsets -- stays on the host.
void gemm_alias(float X[restrict 32][16], float B[restrict 16][16], int r0) {
  for (int i = 0; i < 8; ++i)
    for (int j = 0; j < 16; ++j)
      for (int k = 0; k < 16; ++k)
        X[r0 + i][j] += X[i][k] * B[k][j];
}

// An unsigned offset would wrap: not an affine symbol -- stays on the host.
void gemm_unsigned(float A[restrict 8][16], float B[restrict 16][16],
                   float C[restrict 32][16], unsigned r0) {
  for (int i = 0; i < 8; ++i)
    for (int j = 0; j < 16; ++j)
      for (int k = 0; k < 16; ++k)
        C[r0 + i][j] += A[i][k] * B[k][j];
}

static float A[32][40], B[40][32], C[32][32];
static float A8[8][16], B16[16][16], C32[32][16];
static float A88[16][8], B88[8][8], C328[32][8];

static void fill(void) {
  for (int i = 0; i < 32; ++i)
    for (int k = 0; k < 40; ++k)
      A[i][k] = (float)((i * 3 + k) % 7 - 3);
  for (int k = 0; k < 40; ++k)
    for (int j = 0; j < 32; ++j)
      B[k][j] = (float)((k * 2 + j * 5) % 5 - 2);
  for (int i = 0; i < 32; ++i)
    for (int j = 0; j < 32; ++j)
      C[i][j] = (float)((i + 2 * j) % 5 - 2);
  for (int i = 0; i < 8; ++i)
    for (int k = 0; k < 16; ++k)
      A8[i][k] = (float)((i * 7 + k * 3) % 9 - 4);
  for (int k = 0; k < 16; ++k)
    for (int j = 0; j < 16; ++j)
      B16[k][j] = (float)((k * 5 + j * 11) % 7 - 3);
  for (int i = 0; i < 32; ++i)
    for (int j = 0; j < 16; ++j)
      C32[i][j] = (float)((i * 3 + j) % 5 - 2);
  for (int i = 0; i < 16; ++i)
    for (int k = 0; k < 8; ++k)
      A88[i][k] = (float)((i + 2 * k) % 5 - 2);
  for (int i = 0; i < 8; ++i)
    for (int k = 0; k < 8; ++k)
      B88[i][k] = (float)((3 * i + k) % 7 - 3);
  for (int i = 0; i < 32; ++i)
    for (int j = 0; j < 8; ++j)
      C328[i][j] = (float)((i * j) % 3 - 1);
}

static double sum(const float *p, int n, int w) {
  double s = 0;
  for (int i = 0; i < n; ++i)
    s += p[i] * (double)((i % w) + 1);
  return s;
}

int main(void) {
  fill();
  // The same compiled function at several offsets: the offset is a run-time
  // value, different at each call.
  for (int r0 = 0; r0 <= 24; r0 += 8)
    gemm_rowoff(A8, B16, C32, r0);
  gemm_rowoff(A8, B16, C32, 5);
  gemm_block(A, B, C, 0, 0);
  gemm_block(A, B, C, 19, 20);
  gemm_block(A, B, C, 7, 3);
  gemm_stride(A88, B88, C328, 1);
  gemm_stride(A88, B88, C328, 16);
  gemm_two(A8, B16, C32, 2, 20);
  gemm_alias(C32, B16, 10);
  gemm_unsigned(A8, B16, C32, 3u);
  printf("%.1f %.1f %.1f %g %g %g\n", sum(&C32[0][0], 32 * 16, 16),
         sum(&C[0][0], 32 * 32, 32), sum(&C328[0][0], 32 * 8, 8), C32[29][7],
         C[31][31], C328[17][3]);
  return 0;
}

// PLAN-DAG: dynoffset.c:{{[0-9]+}}:1: note: 'gemm_rowoff' stays on the host: no GEMM the systolic arrays can run was recognized in it (line {{[0-9]+}}: nest 0 of gemm_rowoff__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NOT_VERIFIED: no candidate for the nest: the search is UNKNOWN (no sampled point has events for this group))
// PLAN-DAG: dynoffset.c:{{[0-9]+}}:1: note: 'gemm_block' stays on the host: no GEMM the systolic arrays can run was recognized in it (line {{[0-9]+}}: nest 0 of gemm_block__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NOT_VERIFIED
// PLAN-DAG: dynoffset.c:{{[0-9]+}}:1: note: 'gemm_stride' stays on the host: no GEMM the systolic arrays can run was recognized in it (line {{[0-9]+}}: nest 0 of gemm_stride__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NOT_VERIFIED
// PLAN-DAG: dynoffset.c:{{[0-9]+}}:1: note: 'gemm_two' stays on the host: no GEMM the systolic arrays can run was recognized in it (line {{[0-9]+}}: nest 0 of gemm_two__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NOT_VERIFIED
// PLAN-DAG: dynoffset.c:{{[0-9]+}}:1: note: 'gemm_alias' stays on the host: no GEMM the systolic arrays can run was recognized in it (line {{[0-9]+}}: nest 0 of gemm_alias__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NOT_VERIFIED
// PLAN-DAG: dynoffset.c:{{[0-9]+}}:{{[0-9]+}}: note: 'gemm_unsigned' is outside the supported C subset and is not translated: subscript uses the unsigned parameter 'r0'
// PLAN-NOT: is offloaded
// PLAN:     wrote {{.*}} (0 function(s) offloaded
//
// gemm-opt's systolic target: six nests (gemm_two has two), and a contract of none.
// HANDOFF:     nest 0 of gemm_rowoff__systolic_kernel: no contract: the record's status is NOT_VERIFIED
// HANDOFF:     nest 0 of gemm_block__systolic_kernel: no contract: the record's status is NOT_VERIFIED
// HANDOFF:     nest 0 of gemm_stride__systolic_kernel: no contract: the record's status is NOT_VERIFIED
// HANDOFF:     nest 0 of gemm_two__systolic_kernel: no contract: the record's status is NOT_VERIFIED
// HANDOFF:     nest 1 of gemm_two__systolic_kernel: no contract: the record's status is NOT_VERIFIED
// HANDOFF:     nest 0 of gemm_alias__systolic_kernel: no contract: the record's status is NOT_VERIFIED
// HANDOFF-NOT: accepted
// HANDOFF:     // 0 accepted, 6 refused
//
// The lowering: six nests left, each with the front end's reason, and none lowered.
// REMARKS-COUNT-6: remark: GEMM not lowered from its record: nest {{[01]}} of gemm_{{[a-z]+}}__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NOT_VERIFIED
// REMARKS-NOT: lowered from its record as
//
// Every GEMM of the run is executed on the host processor, fourteen executions in all (the
// calls of main; gemm_two is two).
// CPU-COUNT-14: [systolic-cc] CPU Executed: GEMM #{{[0-9]+}}
// CPU-NOT:      FPGA Executed
// CPU:          2928.0 -649.0 -257.0 -5 6 -1
