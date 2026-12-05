/*
 * dyn_bounds_main.c -- numerical check of dyn_bounds.mlir (run_dyn_bounds.sh).
 *
 * The compiled kernel, whose extents M, N and K are arguments, against the same
 * loop nest written in C, at several sizes of the run that no tile divides.
 * Every element of C's whole 13 x 11 buffer is compared bit for bit (memcmp),
 * the cells the nest does not write included. Small integers: exact in
 * binary32 in any summation order, so the comparison is of which elements were
 * read and written, not of the order of the sums. Two controls per run: the
 * same loops with K - 1 terms must differ from the reference, or the data
 * would not tell a lost remainder apart; and the number of tile invocations is
 * the one the sizes give, (M / 4) * (N / 4) * (K / 4) executions of the tile.
 *
 * No size is bounded from above: M=257, N=129, K=65 runs 64 * 32 * 16 tiles.
 * Every size here but the smallest is outside the scope gemm-opt's checkers
 * verified the nest over ([1, 2]); what the tiles rest on there is said in
 * Systolic/DynamicExtentLowering.h. Runs where the guard fails take the nest
 * as written and must have no invocation: an extent of 0. The runtime calls go
 * to runtime/offload/soft_runtime.c (a software model, NOT the FPGA); the
 * verdict line says so.
 */

#include "systolic_offload.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* A rows x cols window of a buffer whose rows are `width` apart. */
#define MEMREF2D(p, rows, cols, width)                                        \
  (p), (p), (int64_t)0, (int64_t)(rows), (int64_t)(cols), (int64_t)(width),    \
      (int64_t)1

void dyn_gemm(float *, float *, int64_t, int64_t, int64_t, int64_t, int64_t,
              float *, float *, int64_t, int64_t, int64_t, int64_t, int64_t,
              float *, float *, int64_t, int64_t, int64_t, int64_t, int64_t,
              int64_t, int64_t, int64_t);

enum { MAX_M = 257, MAX_N = 129, MAX_K = 65, TILE = 4 };

static float A[MAX_M][MAX_K], B[MAX_K][MAX_N];
static float C[MAX_M][MAX_N], C_ref[MAX_M][MAX_N], C_short[MAX_M][MAX_N];

static unsigned long long invocations_so_far(void) {
  systolic_offload_stats_t rt;
  unsigned long long total = 0;
  systolic_offload_stats(&rt);
  for (int d = 0; d < 4; ++d)
    total += rt.per_device[d];
  return total;
}

/* One run. rows_a ... are the extents the buffers are described with; `tiled`
 * says whether the run-time guard holds. Returns 0 on success. */
static int run(const char *name, int M, int N, int K, int rows_a, int cols_a,
               int rows_b, int cols_b, int rows_c, int cols_c, int tiled) {
  for (int r = 0; r < MAX_M; ++r)
    for (int c = 0; c < MAX_K; ++c)
      A[r][c] = (float)((r * 3 + c * 5 + M) % 7 - 3);
  for (int r = 0; r < MAX_K; ++r)
    for (int c = 0; c < MAX_N; ++c)
      B[r][c] = (float)((r * r + r * 2 + c * 7 + N) % 11 - 5);
  for (int r = 0; r < MAX_M; ++r)
    for (int c = 0; c < MAX_N; ++c)
      C[r][c] = C_ref[r][c] = C_short[r][c] = (float)((r + c + K) % 3 - 1);

  /* dyn_bounds.mlir's loops, in C; and the control, one term short. */
  for (int i = 0; i < M; ++i)
    for (int j = 0; j < N; ++j)
      for (int k = 0; k < K; ++k) {
        C_ref[i][j] += A[i][k] * B[k][j];
        if (k + 1 < K)
          C_short[i][j] += A[i][k] * B[k][j];
      }

  const unsigned long long before = invocations_so_far();
  dyn_gemm(MEMREF2D(&A[0][0], rows_a, cols_a, MAX_K),
           MEMREF2D(&B[0][0], rows_b, cols_b, MAX_N),
           MEMREF2D(&C[0][0], rows_c, cols_c, MAX_N), (int64_t)M, (int64_t)N,
           (int64_t)K);
  const unsigned long long invocations = invocations_so_far() - before;

  long mismatches = 0, control = 0;
  for (int r = 0; r < MAX_M; ++r)
    for (int c = 0; c < MAX_N; ++c) {
      if (memcmp(&C[r][c], &C_ref[r][c], sizeof(float)) != 0) {
        if (mismatches++ == 0)
          printf("%s: first mismatch C[%d][%d]: systolic %g, reference %g\n",
                 name, r, c, C[r][c], C_ref[r][c]);
      }
      if (memcmp(&C_short[r][c], &C_ref[r][c], sizeof(float)) != 0)
        ++control;
    }
  const unsigned long long tiles =
      tiled ? (unsigned long long)(M / TILE) * (N / TILE) * (K / TILE) : 0;
  /* A tile is at least one invocation; a run whose guard fails has none. */
  const int counted = tiled ? (tiles == 0 ? invocations == 0
                                          : invocations >= tiles &&
                                                invocations % tiles == 0)
                            : invocations == 0;
  const int told = M == 0 || N == 0 || K == 0 || control > 0;
  printf("%s: M=%d N=%d K=%d: %s; %llu tile execution(s) expected, %llu "
         "invocation(s); control differs in %ld cell(s); mismatching elements "
         "= %ld of %d\n",
         name, M, N, K, tiled ? "guard holds" : "guard fails", tiles,
         invocations, control, mismatches, MAX_M * MAX_N);
  return mismatches == 0 && counted && told ? 0 : 1;
}

int main(void) {
  int failures = 0;
  /* The guard holds: sizes no tile divides, then some, in buffers described
   * at their full extents. */
  failures += run("unaligned-7x5x9", 7, 5, 9, MAX_M, MAX_K, MAX_K, MAX_N, MAX_M, MAX_N, 1);
  failures += run("unaligned-13x11x6", 13, 11, 6, MAX_M, MAX_K, MAX_K, MAX_N, MAX_M, MAX_N, 1);
  failures += run("smaller-than-a-tile-3x2x1", 3, 2, 1, MAX_M, MAX_K, MAX_K, MAX_N, MAX_M, MAX_N, 1);
  failures += run("aligned-12x8x8", 12, 8, 8, MAX_M, MAX_K, MAX_K, MAX_N, MAX_M, MAX_N, 1);
  failures += run("large-257x129x65", 257, 129, 65, MAX_M, MAX_K, MAX_K, MAX_N, MAX_M, MAX_N, 1);
  failures += run("large-unaligned-255x127x63", 255, 127, 63, MAX_M, MAX_K, MAX_K, MAX_N, MAX_M, MAX_N, 1);
  /* The same buffers described as windows that just hold the run: extents equal
   * to M, N and K. The guard holds with nothing to spare. */
  failures += run("exact-extents-7x5x9", 7, 5, 9, 7, 9, 9, 5, 7, 5, 1);
  /* The guard fails (an extent of the run is 0): the nest as written, which
   * runs nothing. */
  failures += run("guard-fails-M-is-0", 0, 5, 9, MAX_M, MAX_K, MAX_K, MAX_N, MAX_M, MAX_N, 0);
  failures += run("guard-fails-K-is-0", 7, 5, 0, MAX_M, MAX_K, MAX_K, MAX_N, MAX_M, MAX_N, 0);

  systolic_offload_stats_t rt;
  systolic_offload_stats(&rt);
  systolic_offload_close();
  printf("runtime backend = %s\n", rt.backend);
  printf("failed invocations = %llu (first rc = %d)\n", rt.failed,
         rt.first_error);
  printf("failing runs = %d of 9\n", failures);
  const int pass = failures == 0 && rt.failed == 0;
  printf("Verification (%s): %s\n",
         rt.is_hardware ? "FPGA hardware" : "software runtime model, not FPGA",
         pass ? "PASS" : "FAIL");
  return pass ? 0 : 1;
}
