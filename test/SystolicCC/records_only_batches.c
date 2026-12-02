// REQUIRES: cfront-clang, gemm-opt
//
// systolic-cc on the two second readings of a record (Systolic/NestRecordChecks.h,
// RecordReading::Batches), end to end, and on the order each keeps.
//
// tiled is C[i + j] += A[i][k] * B[k][j] with i and j tiled (affine_tiled_min.c, r1_adjacent):
// its record is a box whose outputs may share a cell of C, read as ordered output batches. The
// loop of i is kept around the tiles and each of its iterations is a GEMM of 1 x 6 x 6: a cell
// gets, for i ascending, the sum over k of that i's products. ewise is C[i + j - 2k][i + 2j + k]
// += A[i + j - 2k][i + j + k] * B[i + j + k][i + 2j + k] (affine_skewed_views.c, sv_test2_box):
// its record is pointwise, and every iteration of its three loops is one multiply-accumulate, in
// the nest's order. An element-wise nest has no reduction for an array to run and costs an
// invocation per iteration, so it is offloaded only with --allow-scalar-elementwise-offload
// (gemm-opt's option of that name for the hand-off, and the pass's scalar-elementwise=true);
// without it gemm-opt's systolic target does not hand ewise off, it stays on the host, and
// tiled is offloaded all the same.
//
// The order is what this test is about, so the data is chosen for the order of a cell's
// additions to show in its bits. (The other fixtures use integer-valued data, on which every
// order gives the same bits; --verify, which compares an offloaded call bitwise with the
// function as written, is for such data and is not used here: on other data a tile's sum from
// zero is not the nest's own association.)
//
//   ewise  A tile adds one product to a cell, as the nest does, so the offloaded function is
//          compared bitwise with the loops as written. 9 cells of C get two contributions,
//          those of (i, j, 0) and of (i + 5, j - 3, 1), in that order. The data makes the
//          first 1 and the second -2^24 on a cell that holds 2^24: (2^24 + 1) - 2^24 is 0, and
//          (2^24 - 2^24) + 1 is 1. With the loops run backward those 9 cells differ.
//   tiled  A tile sums a cell's six products of one i from zero and adds the sum to the cell,
//          which the reassociation permission allows. The offloaded function is compared
//          bitwise with that sum written out on the CPU, batch by batch with i ascending; the
//          same with i descending, the order another batch loop would give, differs. Data of
//          widely different magnitudes.
//
// Inputs/records_only_batches.json: the records of this file's functions, as gemm-opt writes
// them (Inputs/README.md). Software runtime model (NOT the FPGA).
//
// By default: the element-wise nest stays on the host.
// RUN: %systolic-cc --fp-reassociation --explain --nest-records %S/Inputs/records_only_batches.json %s -o %t.default 2>&1 | FileCheck %s --check-prefix=DEFAULT
// DEFAULT-DAG: note: 'tiled' is offloaded: 2 systolic tile invocation(s) on the 1x8x8 + 3x4x4 fleet; 14 invocation(s) per call (the loops around them repeat them)
// DEFAULT-DAG: note: 'ewise' stays on the host
// RUN: FileCheck %s --check-prefix=DEFAULT-REMARKS --input-file=%t.default.systolic/20-remarks.txt
// DEFAULT-REMARKS: remark: GEMM not lowered from its record: nest 0 of ewise__systolic_kernel: the front end (gemm-opt --target=systolic) did not hand the nest off: every level of the contract is a batch level and each of their points is one multiply-accumulate (an element-wise nest: a GEMM of 1 x 1 x 1 per iteration), which is handed off only with --allow-scalar-elementwise-offload
// RUN: FileCheck %s --check-prefix=DEFAULT-HANDOFF --input-file=%t.default.systolic/15-handoff.txt
// DEFAULT-HANDOFF: nest 0 of tiled__systolic_kernel: target systolic: accepted
// DEFAULT-HANDOFF: nest 0 of ewise__systolic_kernel: target systolic: refused: every level of the contract is a batch level
// RUN: %t.default > %t.default.out 2> %t.default.err
// RUN: FileCheck %s --check-prefix=DEFAULT-ORDER --input-file=%t.default.out
// DEFAULT-ORDER: ewise invocations: 0
// DEFAULT-ORDER: ewise offloaded vs the loops as written: bitwise equal
// DEFAULT-ORDER: tiled invocations: 14
// DEFAULT-ORDER: tiled offloaded vs batches of i ascending: bitwise equal
//
// With the option: both are offloaded.
// RUN: %systolic-cc --fp-reassociation --explain --allow-scalar-elementwise-offload --nest-records %S/Inputs/records_only_batches.json %s -o %t 2>&1 | FileCheck %s --check-prefix=PLAN
// PLAN-DAG: note: 'tiled' is offloaded: 2 systolic tile invocation(s) on the 1x8x8 + 3x4x4 fleet; 14 invocation(s) per call (the loops around them repeat them)
// PLAN-DAG: note: 'ewise' is offloaded: 1 systolic tile invocation(s) on the 1x8x8 + 3x4x4 fleet; 96 invocation(s) per call (the loops around them repeat them)
// RUN: FileCheck %s --check-prefix=REMARKS --input-file=%t.systolic/20-remarks.txt
// REMARKS-DAG: remark: GEMM 1x6x6 of nest 0 of tiled__systolic_kernel lowered from its record as 2 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; ordered output batches: two outputs of the record may share a cell of C, so the loop of I, the nest's outermost, is kept as a batch loop
// RUN: FileCheck %s --check-prefix=HANDOFF --input-file=%t.systolic/15-handoff.txt
// HANDOFF: nest 0 of tiled__systolic_kernel: target systolic: accepted
// HANDOFF: nest 0 of ewise__systolic_kernel: target systolic: accepted
// RUN: grep -c "scalar-elementwise=true" %t.systolic/commands.txt | FileCheck %s --check-prefix=PASSOPT
// PASSOPT: 2
// REMARKS-DAG: remark: GEMM 1x1x1 of nest 0 of ewise__systolic_kernel lowered from its record as 1 exact region(s) (formulas: {{.*}}; every loop of the nest a batch loop, one multiply-accumulate per iteration in the nest's order)
// RUN: %t > %t.out 2> %t.err
// RUN: FileCheck %s --check-prefix=ORDER --input-file=%t.out
// ORDER: ewise invocations: 96
// ORDER: ewise offloaded vs the loops as written: bitwise equal
// ORDER: ewise the loops as written vs the loops run backward: 9 of 315 cells differ
// ORDER: ewise offloaded vs the loops run backward: DIFFERENT
// ORDER: tiled invocations: 14
// ORDER: tiled offloaded vs batches of i ascending: bitwise equal
// ORDER: tiled batches of i ascending vs batches of i descending: {{[1-9][0-9]*}} of 12 cells differ
// ORDER: tiled offloaded vs batches of i descending: DIFFERENT

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "systolic_offload.h"

#define MIN(a, b) ((a) < (b) ? (a) : (b))

void tiled(float A[restrict 7][6], float B[restrict 6][6], float C[restrict 12]) {
  for (int ii = 0; ii < 7; ii += 4) for (int i = ii; i < MIN(ii + 4, 7); ++i) for (int jj = 0; jj < 6; jj += 4) for (int j = jj; j < MIN(jj + 4, 6); ++j) for (int k = 0; k < 6; ++k)
    C[i + j] += A[i][k] * B[k][j];
}

void ewise(float A[restrict 15][16], float B[restrict 16][21], float C[restrict 15][21]) {
  for (int i = 2; i < 10; ++i) for (int j = 0; j < 6; ++j) for (int k = 0; k < 2; ++k)
    C[i + j - 2 * k][i + 2 * j + k] += A[i + j - 2 * k][i + j + k] * B[i + j + k][i + 2 * j + k];
}

static float mul(float a, float b) { return a * b; }
static float add(float a, float b) { return a + b; }
// The loops of ewise as written, and run backward.
static void ewise_written(float A[15][16], float B[16][21], float C[15][21]) {
  for (int i = 2; i < 10; ++i) for (int j = 0; j < 6; ++j) for (int k = 0; k < 2; ++k)
    C[i + j - 2 * k][i + 2 * j + k] = add(C[i + j - 2 * k][i + 2 * j + k], mul(A[i + j - 2 * k][i + j + k], B[i + j + k][i + 2 * j + k]));
}
static void ewise_backward(float A[15][16], float B[16][21], float C[15][21]) {
  for (int i = 9; i >= 2; --i) for (int j = 5; j >= 0; --j) for (int k = 1; k >= 0; --k)
    C[i + j - 2 * k][i + 2 * j + k] = add(C[i + j - 2 * k][i + 2 * j + k], mul(A[i + j - 2 * k][i + j + k], B[i + j + k][i + 2 * j + k]));
}
// What ordered output batches compute: for each i in turn, for each j, the six products of
// (i, j) summed from zero in the order of k and the sum added to C[i + j].
static void batches(float A[7][6], float B[6][6], float C[12], int descending) {
  for (int n = 0; n < 7; ++n) {
    int i = descending ? 6 - n : n;
    for (int j = 0; j < 6; ++j) {
      float sum = 0.0f;
      for (int k = 0; k < 6; ++k) sum = add(sum, mul(A[i][k], B[k][j]));
      C[i + j] = add(C[i + j], sum);
    }
  }
}

static unsigned state = 12345u;
static float nasty(void) {
  state = state * 1103515245u + 12345u;
  int e = (int)((state >> 16) % 41) - 20;          // exponents from -20 to 20
  state = state * 1103515245u + 12345u;
  float frac = 1.0f + (float)((state >> 8) & 0xffff) / 65536.0f;
  state = state * 1103515245u + 12345u;
  return ((state >> 20) & 1 ? -1.0f : 1.0f) * ldexpf(frac, e);
}
static void fill(float *p, int n) { for (int e = 0; e < n; ++e) p[e] = nasty(); }
static unsigned long long inv(void) { systolic_offload_stats_t s; systolic_offload_stats(&s); return s.per_device[0]+s.per_device[1]+s.per_device[2]+s.per_device[3]; }
static int differing(const float *a, const float *b, int n) {
  int count = 0;
  for (int e = 0; e < n; ++e) count += memcmp(&a[e], &b[e], sizeof(float)) != 0;
  return count;
}

int main(void) {
  int failed = 0;
  {
    static float A[15][16], B[16][21], C0[15][21], C[15][21], W[15][21], R[15][21];
    // A[r][c] is read at c - r = 3k: 1 where k is 0, -2^24 where k is 1. B is 1, C is 2^24.
    for (int r = 0; r < 15; ++r) for (int c = 0; c < 16; ++c) A[r][c] = c == r ? 1.0f : c == r + 3 ? -16777216.0f : 0.0f;
    for (int r = 0; r < 16; ++r) for (int c = 0; c < 21; ++c) B[r][c] = 1.0f;
    for (int r = 0; r < 15; ++r) for (int c = 0; c < 21; ++c) C0[r][c] = 16777216.0f;
    memcpy(C, C0, sizeof C); memcpy(W, C0, sizeof W); memcpy(R, C0, sizeof R);
    unsigned long long before = inv();
    ewise(A, B, C);
    unsigned long long n = inv() - before;
    ewise_written(A, B, W); ewise_backward(A, B, R);
    printf("ewise invocations: %llu\n", n);
    printf("ewise offloaded vs the loops as written: %s\n", memcmp(C, W, sizeof C) == 0 ? "bitwise equal" : "DIFFERENT");
    printf("ewise the loops as written vs the loops run backward: %d of %d cells differ\n", differing(&W[0][0], &R[0][0], 315), 315);
    printf("ewise offloaded vs the loops run backward: %s\n", memcmp(C, R, sizeof C) == 0 ? "bitwise equal" : "DIFFERENT");
    failed |= memcmp(C, W, sizeof C) != 0;
  }
  {
    static float A[7][6], B[6][6], C0[12], C[12], U[12], D[12];
    fill(&A[0][0], 42); fill(&B[0][0], 36); fill(C0, 12);
    memcpy(C, C0, sizeof C); memcpy(U, C0, sizeof U); memcpy(D, C0, sizeof D);
    unsigned long long before = inv();
    tiled(A, B, C);
    unsigned long long n = inv() - before;
    batches(A, B, U, 0); batches(A, B, D, 1);
    printf("tiled invocations: %llu\n", n);
    printf("tiled offloaded vs batches of i ascending: %s\n", memcmp(C, U, sizeof C) == 0 ? "bitwise equal" : "DIFFERENT");
    printf("tiled batches of i ascending vs batches of i descending: %d of %d cells differ\n", differing(U, D, 12), 12);
    printf("tiled offloaded vs batches of i descending: %s\n", memcmp(C, D, sizeof C) == 0 ? "bitwise equal" : "DIFFERENT");
    failed |= memcmp(C, U, sizeof C) != 0;
  }
  return failed;
}
