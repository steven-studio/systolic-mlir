// REQUIRES: cfront-clang, gemm-opt
//
// Refusal only. Calls whose integer parameters put an accessed row before the
// array's first element: C[r0 + i][j] with r0 < 0 on a pointer into the middle
// of the caller's array -- legal C -- and, in the same functions, calls whose
// rows are all at 0 or after. Where a view begins is known only when the
// function is called, and gemm-opt verifies nothing of such a nest: its record
// is NOT_VERIFIED (no sampled point has events for the group), its systolic
// target makes no contract of it, and the lowering leaves every nest it was
// not handed. Two layers, and each can only refuse: no function of this file
// is offloaded, by either submission mode, whatever the sign of the offset.
// (The legacy frontend this project had offloaded all five and sent the calls
// with a negative row to the CPU at run time; that none is offloaded here is
// a known gap of the records, not an error.)
//
// What is checked is that the refusal is safe: every function stays as
// written, compiled by clang; no kernel and no shim is made; every GEMM runs
// on the CPU and says so, even when the software runtime model claims to be
// the FPGA (SOFT_RUNTIME_MOCK_HARDWARE=1) and when it is told to fail an
// invocation (SOFT_RUNTIME_FAULT: there is none to fail); every row of the
// caller's arrays, those before the pointer among them, equals the program
// compiled by clang alone; and with --verify there is nothing to compare and
// no mismatch. Software runtime model (NOT the FPGA).
//
// The records are Inputs/negoffset.json, as gemm-opt writes them of this file
// (Inputs/README.md).
//
// Nothing is left of an earlier compile into the same directories.
// RUN: rm -rf %t.systolic %t.a.systolic %t.v.systolic
// RUN: %systolic-cc --nest-records %S/Inputs/negoffset.json --fp-reassociation --explain %s -o %t 2>&1 | FileCheck %s --check-prefix=PLAN
// RUN: FileCheck %s --check-prefix=HANDOFF --input-file=%t.systolic/15-handoff.txt
// RUN: FileCheck %s --check-prefix=REMARKS --input-file=%t.systolic/20-remarks.txt
// RUN: not grep "systolic.matmul_tile" %t.systolic/20-systolic.mlir
// RUN: not ls %t.systolic/30-kernels.mlir %t.systolic/70-kernels.o %t.systolic/85-shim.c
// RUN: %host-cc -std=c11 %s -o %t.cpu
// RUN: %t.cpu > %t.cpu.out
//
// RUN: %t > %t.soft
// RUN: FileCheck %s --check-prefix=HOST --input-file=%t.soft
// RUN: grep -v '^\[systolic-cc\]' %t.soft | diff %t.cpu.out -
// RUN: env SOFT_RUNTIME_MOCK_HARDWARE=1 %t > %t.mock
// RUN: FileCheck %s --check-prefix=HOST --input-file=%t.mock
// RUN: grep -v '^\[systolic-cc\]' %t.mock | diff %t.cpu.out -
// RUN: env SOFT_RUNTIME_MOCK_HARDWARE=1 SOFT_RUNTIME_FAULT=fail SOFT_RUNTIME_FAULT_AT=0 %t | grep -v '^\[systolic-cc\]' | diff %t.cpu.out -
// RUN: env SOFT_RUNTIME_MOCK_HARDWARE=1 SOFT_RUNTIME_FAULT=fail SOFT_RUNTIME_FAULT_AT=1 %t | grep -v '^\[systolic-cc\]' | diff %t.cpu.out -
//
// RUN: %systolic-cc --nest-records %S/Inputs/negoffset.json --submission async --fp-reassociation --explain %s -o %t.a 2>&1 | FileCheck %s --check-prefix=PLAN
// RUN: not ls %t.a.systolic/70-kernels.o
// RUN: env SOFT_RUNTIME_MOCK_HARDWARE=1 %t.a > %t.a.mock
// RUN: FileCheck %s --check-prefix=HOST --input-file=%t.a.mock
// RUN: grep -v '^\[systolic-cc\]' %t.a.mock | diff %t.cpu.out -
//
// RUN: %systolic-cc --nest-records %S/Inputs/negoffset.json --fp-reassociation --verify %s -o %t.v > /dev/null 2>&1
// RUN: env SOFT_RUNTIME_MOCK_HARDWARE=1 %t.v > %t.v.out 2> %t.v.err
// RUN: not grep -i -E "verified:|mismatch|ran on the CPU" %t.v.err
// RUN: grep -v '^\[systolic-cc\]' %t.v.out | diff %t.cpu.out -

#include <stdio.h>

// The output at a run-time row offset: rows r0 .. r0 + 15.
void gemm_rows(float A[restrict 16][16], float B[restrict 16][8],
               float C[restrict 48][8], int r0) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j)
      for (int k = 0; k < 16; ++k)
        C[r0 + i][j] += A[i][k] * B[k][j];
}

// An input read at a run-time row offset (the output from row 0).
void gemm_arows(float A[restrict 48][16], float B[restrict 16][8],
                float C[restrict 16][8], int r0) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j)
      for (int k = 0; k < 16; ++k)
        C[i][j] += A[r0 + i][k] * B[k][j];
}

// A negative coefficient on the parameter: rows -s .. 15 - s.
void gemm_back(float A[restrict 16][16], float B[restrict 16][8],
               float C[restrict 48][8], int s) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j)
      for (int k = 0; k < 16; ++k)
        C[i - s][j] += A[i][k] * B[k][j];
}

// A static access and an offset one to the same array: the minimum is
// min(0, r0 + 16), the extent max(16, r0 + 32).
void gemm_mixed(float A[restrict 16][16], float B[restrict 16][8],
                float C[restrict 48][8], int r0) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j)
      for (int k = 0; k < 16; ++k)
        C[i][j] += A[i][k] * B[k][j];
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j)
      for (int k = 0; k < 16; ++k)
        C[r0 + i + 16][j] += A[i][k] * B[k][j];
}

// Two parameters in one subscript: the minimum is r0 + r1.
void gemm_two(float A[restrict 16][16], float B[restrict 16][8],
              float C[restrict 48][8], int r0, int r1) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j)
      for (int k = 0; k < 16; ++k)
        C[r0 + r1 + i][j] += A[i][k] * B[k][j];
}

#define ROWS 80
static float A[16][16], B[16][8], C16[16][8];
static float bigC[ROWS][8];   // the output views point into its middle
static float bigA[ROWS][16];  // and so do the input views

static void reset(void) {
  for (int i = 0; i < 16; ++i)
    for (int k = 0; k < 16; ++k)
      A[i][k] = (float)((i * 3 + k) % 7 - 3);
  for (int k = 0; k < 16; ++k)
    for (int j = 0; j < 8; ++j)
      B[k][j] = (float)((k * 5 + j * 3) % 5 - 2);
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 8; ++j)
      C16[i][j] = (float)((i + j) % 3 - 1);
  for (int i = 0; i < ROWS; ++i)
    for (int j = 0; j < 8; ++j)
      bigC[i][j] = (float)((i * 7 + j) % 5 - 2);
  for (int i = 0; i < ROWS; ++i)
    for (int k = 0; k < 16; ++k)
      bigA[i][k] = (float)((i + 2 * k) % 9 - 4);
}

// Every element of the caller's arrays, each weighted by its position.
static double sum(const float *p, int n) {
  double s = 0;
  for (int i = 0; i < n; ++i)
    s += p[i] * (double)(i % 13 + 1) * (double)(i / 13 + 1);
  return s;
}

static void show(const char *what) {
  printf("%s: %.1f %.1f\n", what, sum(&bigC[0][0], ROWS * 8), sum(&C16[0][0], 16 * 8));
}

int main(void) {
  reset(); gemm_rows(A, B, &bigC[32], -4);   show("rows -4");    // min -4
  reset(); gemm_rows(A, B, &bigC[32], -16);  show("rows -16");   // extent 0
  reset(); gemm_rows(A, B, &bigC[32], -24);  show("rows -24");   // extent < 0
  reset(); gemm_rows(A, B, &bigC[32], 0);    show("rows 0");     // min 0
  reset(); gemm_rows(A, B, &bigC[32], 5);    show("rows 5");
  reset(); gemm_arows(&bigA[32], B, C16, -6); show("arows -6");  // an input before its pointer
  reset(); gemm_arows(&bigA[32], B, C16, 3);  show("arows 3");
  reset(); gemm_back(A, B, &bigC[32], 3);    show("back 3");     // min -3
  reset(); gemm_back(A, B, &bigC[32], -2);   show("back -2");    // min 2
  reset(); gemm_mixed(A, B, &bigC[32], -20); show("mixed -20");  // min(0, -4)
  reset(); gemm_mixed(A, B, &bigC[32], -16); show("mixed -16");  // min(0, 0)
  reset(); gemm_two(A, B, &bigC[32], 4, -6); show("two 4 -6");   // min -2
  reset(); gemm_two(A, B, &bigC[32], 6, -6); show("two 6 -6");   // min 0
  return 0;
}

// PLAN-DAG: negoffset.c:{{[0-9]+}}:1: note: 'gemm_rows' stays on the host: no GEMM the systolic arrays can run was recognized in it (line {{[0-9]+}}: nest 0 of gemm_rows__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NOT_VERIFIED: no candidate for the nest: the search is UNKNOWN (no sampled point has events for this group))
// PLAN-DAG: negoffset.c:{{[0-9]+}}:1: note: 'gemm_arows' stays on the host: no GEMM the systolic arrays can run was recognized in it (line {{[0-9]+}}: nest 0 of gemm_arows__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NOT_VERIFIED: no candidate for the nest: the search is UNKNOWN (no sampled point has events for this group))
// PLAN-DAG: negoffset.c:{{[0-9]+}}:1: note: 'gemm_back' stays on the host: no GEMM the systolic arrays can run was recognized in it (line {{[0-9]+}}: nest 0 of gemm_back__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NOT_VERIFIED: no candidate for the nest: the search is UNKNOWN (no sampled point has events for this group))
// PLAN-DAG: negoffset.c:{{[0-9]+}}:1: note: 'gemm_mixed' stays on the host: no GEMM the systolic arrays can run was recognized in it (line {{[0-9]+}}: nest 0 of gemm_mixed__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NOT_VERIFIED: no candidate for the nest: the search is UNKNOWN (no sampled point has events for this group))
// PLAN-DAG: negoffset.c:{{[0-9]+}}:1: note: 'gemm_two' stays on the host: no GEMM the systolic arrays can run was recognized in it (line {{[0-9]+}}: nest 0 of gemm_two__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NOT_VERIFIED: no candidate for the nest: the search is UNKNOWN (no sampled point has events for this group))
// PLAN-NOT: is offloaded
// PLAN:     wrote {{.*}} (0 function(s) offloaded
//
// gemm-opt's systolic target: six nests (gemm_mixed has two), and a contract of none.
// HANDOFF-COUNT-6: __systolic_kernel: no contract: the record's status is NOT_VERIFIED
// HANDOFF-NOT:     accepted
// HANDOFF:         // 0 accepted, 6 refused
//
// The lowering: six nests left, each with the front end's reason, and none lowered.
// REMARKS-COUNT-6: remark: GEMM not lowered from its record: nest {{[01]}} of gemm_{{[a-z]+}}__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: the record's status is NOT_VERIFIED
// REMARKS-NOT: lowered from its record as
//
// Every GEMM of the run is executed on the host processor: the fifteen of main, in order,
// whatever the sign of the row offset.
// HOST:      [systolic-cc] CPU Executed: GEMM #1
// HOST-NEXT: rows -4:
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #2
// HOST-NEXT: rows -16:
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #3
// HOST-NEXT: rows -24:
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #4
// HOST-NEXT: rows 0:
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #5
// HOST-NEXT: rows 5:
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #6
// HOST-NEXT: arows -6:
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #7
// HOST-NEXT: arows 3:
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #8
// HOST-NEXT: back 3:
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #9
// HOST-NEXT: back -2:
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #10
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #11
// HOST-NEXT: mixed -20:
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #12
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #13
// HOST-NEXT: mixed -16:
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #14
// HOST-NEXT: two 4 -6:
// HOST-NEXT: [systolic-cc] CPU Executed: GEMM #15
// HOST-NEXT: two 6 -6:
// HOST-NOT:  FPGA Executed
