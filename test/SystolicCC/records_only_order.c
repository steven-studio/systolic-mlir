// REQUIRES: cfront-clang
//
// systolic-cc --records-only on a batch loop that is moved out of the GEMM's loops and run
// downward. C[i + k][j] += A[i][k] * B[k][j] is a rank-1 update for each k (K has one value),
// k the innermost loop, and a cell of C is written at several k: (i, k) and (i + 1, k - 1)
// write one row. The lowering emits the batch loop around the tiles only when every cell gets
// its contributions in the nest's order, which it evaluates at every iteration of the nest: a
// cell gets them with i ascending, so k descending, and the loop is run downward.
//
// The order is what this test is about, so the data is of widely different magnitudes: the
// order of a cell's additions shows in its bits. (The other fixtures use integer-valued data,
// on which every order gives the same bits.) K is 1, so a tile adds one product to a cell, as
// the nest does. The offloaded function is compared bitwise with the loops as written; the
// same sum with k outermost and upward, the order a batch loop run upward would give, differs.
// Inputs/records_only_order.json: the records of this file's function, written by
// gemm-opt-mlir's generalized-gemm-nest-report. Software runtime model (NOT the FPGA).
//
// RUN: %systolic-cc --fp-reassociation --verify --explain --records-only --nest-records %S/Inputs/records_only_order.json %s -o %t 2>&1 | FileCheck %s --check-prefix=PLAN
// PLAN: note: 'rank1' is offloaded: 1 systolic tile invocation(s) on the 1x8x8 + 3x4x4 fleet; 8 invocation(s) per call (the loops around them repeat them)
// RUN: FileCheck %s --check-prefix=REMARKS --input-file=%t.systolic/20-remarks.txt
// REMARKS: remark: GEMM 8x8x1 of nest 0 of rank1__systolic_kernel lowered from its record as 1 exact region(s) (formulas: the record's views of A, B and C are the nest's own index arithmetic; K has one value and no loop; 1 batch loop(s) from among the GEMM's loops now around it, every cell's contributions in the nest's order at each of the nest's iterations, batch loop 0 run downward for that)
// RUN: %t > %t.out 2> %t.err
// RUN: FileCheck %s --check-prefix=VERIFY --input-file=%t.err
// VERIFY: rank1 ({{.*}}): verified: 120 elements equal the CPU reference (bitwise)
// RUN: FileCheck %s --check-prefix=ORDER --input-file=%t.out
// ORDER: invocations: 8
// ORDER: offloaded vs the loops as written: bitwise equal
// ORDER: the loops as written vs k outermost downward: bitwise equal
// ORDER: the loops as written vs k outermost upward: {{[1-9][0-9]*}} of 120 cells differ
// ORDER: offloaded vs k outermost upward: DIFFERENT

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "systolic_offload.h"

void rank1(float A[restrict 8][8], float B[restrict 8][8], float C[restrict 15][8]) {
  for (int i = 0; i < 8; ++i) for (int j = 0; j < 8; ++j) for (int k = 0; k < 8; ++k)
    C[i + k][j] += A[i][k] * B[k][j];
}

static float mul(float a, float b) { return a * b; }
// The loops as written.
static void as_written(float A[8][8], float B[8][8], float C[15][8]) {
  for (int i = 0; i < 8; ++i) for (int j = 0; j < 8; ++j) for (int k = 0; k < 8; ++k)
    C[i + k][j] = C[i + k][j] + mul(A[i][k], B[k][j]);
}
// The batch loop outermost, upward: another order of each cell's sum.
static void k_upward(float A[8][8], float B[8][8], float C[15][8]) {
  for (int k = 0; k < 8; ++k) for (int i = 0; i < 8; ++i) for (int j = 0; j < 8; ++j)
    C[i + k][j] = C[i + k][j] + mul(A[i][k], B[k][j]);
}
// The batch loop outermost, downward: what the lowering emits.
static void k_downward(float A[8][8], float B[8][8], float C[15][8]) {
  for (int k = 7; k >= 0; --k) for (int i = 0; i < 8; ++i) for (int j = 0; j < 8; ++j)
    C[i + k][j] = C[i + k][j] + mul(A[i][k], B[k][j]);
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
static unsigned long long inv(void) { systolic_offload_stats_t s; systolic_offload_stats(&s); return s.per_device[0]+s.per_device[1]+s.per_device[2]+s.per_device[3]; }

int main(void) {
  static float A[8][8], B[8][8], C0[15][8], C[15][8], W[15][8], U[15][8], D[15][8];
  for (int i = 0; i < 8; ++i) for (int j = 0; j < 8; ++j) { A[i][j] = nasty(); B[i][j] = nasty(); }
  for (int i = 0; i < 15; ++i) for (int j = 0; j < 8; ++j) C0[i][j] = nasty();
  memcpy(C, C0, sizeof C); memcpy(W, C0, sizeof W); memcpy(U, C0, sizeof U); memcpy(D, C0, sizeof D);
  unsigned long long before = inv();
  rank1(A, B, C);
  unsigned long long n = inv() - before;
  as_written(A, B, W); k_upward(A, B, U); k_downward(A, B, D);
  int cells = 0, upward_differs = 0;
  for (int i = 0; i < 15; ++i) for (int j = 0; j < 8; ++j) { ++cells; upward_differs += memcmp(&W[i][j], &U[i][j], sizeof(float)) != 0; }
  printf("invocations: %llu\n", n);
  printf("offloaded vs the loops as written: %s\n", memcmp(C, W, sizeof C) == 0 ? "bitwise equal" : "DIFFERENT");
  printf("the loops as written vs k outermost downward: %s\n", memcmp(W, D, sizeof W) == 0 ? "bitwise equal" : "DIFFERENT");
  printf("the loops as written vs k outermost upward: %d of %d cells differ\n", upward_differs, cells);
  printf("offloaded vs k outermost upward: %s\n", memcmp(C, U, sizeof C) == 0 ? "bitwise equal" : "DIFFERENT");
  return memcmp(C, W, sizeof C) != 0;
}
