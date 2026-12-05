/*
 * dyn_bounds_orcjit_main.c -- EXPERIMENTAL (branch feat/dynamic-orcjit-hetero): numerical
 * check of dyn_bounds.mlir compiled with dynamic-strategy=orcjit-hetero
 * (run_dyn_bounds_orcjit.sh), and, built with -DSTRATEGY_TILES, of the same kernel compiled
 * with the default strategy (tiles of 4 x 4 x 4), for the comparison of times.
 *
 * As dyn_bounds_main.c: the compiled kernel, whose extents M, N and K are arguments, against
 * the same loop nest written in C. Every element of C's whole 257 x 129 buffer is compared bit
 * for bit (memcmp), the cells the nest does not write included. Small integers: exact in
 * binary32 in any summation order. A control, the same loops with K - 1 terms, must differ
 * from the reference.
 *
 * With orcjit-hetero, each call that passes the run-time test calls the runtime
 * (systolic_orcjit.h), which specializes the GEMM to the call's M, N and K, plans it over the
 * 1x8x8 + 3x4x4 fleet with the static lowering's planner and compiles it at the first call of
 * a shape, and runs the compiled function from its cache at the next. Checked per call: the
 * runtime ran the GEMM; the call was a cache hit exactly when the shape was seen before; the
 * plan's tiles on each device equal the invocations of that device the software model counted
 * (devices in the fleet's order: @acc_8x8_0 is device 0, @acc_4x4_0..2 are devices 1..3); and
 * at 64x64x64, 257x129x65 and 255x127x63 the 8x8 and the 4x4s both ran tiles. Runs where the
 * test fails (an extent of 0) take the nest as written: no call of the runtime, no
 * invocation.
 *
 * Times: the wall time of each call of the kernel (clock_gettime, CLOCK_MONOTONIC), and, from
 * the runtime, the compilation of a new shape (specialization, lowering, JIT) and the run of
 * the compiled function. The FPGA runtime is runtime/offload/soft_runtime.c, a software model,
 * NOT the FPGA: a run time here is the model's, which computes every tile on the CPU.
 */

/* clock_gettime under -std=c11. */
#define _POSIX_C_SOURCE 199309L

#include "systolic_offload.h"
#ifndef STRATEGY_TILES
#include "systolic_orcjit.h"
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* A rows x cols window of a buffer whose rows are `width` apart. */
#define MEMREF2D(p, rows, cols, width)                                        \
  (p), (p), (int64_t)0, (int64_t)(rows), (int64_t)(cols), (int64_t)(width),    \
      (int64_t)1

void dyn_gemm(float *, float *, int64_t, int64_t, int64_t, int64_t, int64_t,
              float *, float *, int64_t, int64_t, int64_t, int64_t, int64_t,
              float *, float *, int64_t, int64_t, int64_t, int64_t, int64_t,
              int64_t, int64_t, int64_t);

enum { MAX_M = 257, MAX_N = 129, MAX_K = 65, MAX_CALLS = 64 };

static float A[MAX_M][MAX_K], B[MAX_K][MAX_N];
static float C[MAX_M][MAX_N], C_ref[MAX_M][MAX_N], C_short[MAX_M][MAX_N];

#ifdef STRATEGY_TILES
static const char *const strategy = "tiles";
#else
static const char *const strategy = "orcjit-hetero";
#endif

static uint64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static void per_device(unsigned long long out[4]) {
  systolic_offload_stats_t rt;
  systolic_offload_stats(&rt);
  for (int d = 0; d < 4; ++d)
    out[d] = rt.per_device[d];
}

/* What one call measured, for the summary. */
typedef struct {
  const char *name;
  int M, N, K, hit;
  double wall_ms, compile_ms, specialize_ms, lower_ms, jit_ms, run_ms;
  unsigned long long invocations[4];
} call_t;

static call_t calls[MAX_CALLS];
static int ncalls;

/* One call of the kernel. rows_a ... are the extents the buffers are described with;
 * `guard` says whether the run-time test holds, `expect_hit` whether the shape was compiled
 * before, `both` whether the 8x8 and the 4x4s must both run tiles. Returns 0 on success. */
static int run(const char *name, int M, int N, int K, int rows_a, int cols_a, int rows_b,
               int cols_b, int rows_c, int cols_c, int guard, int expect_hit, int both) {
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

  unsigned long long before[4], after[4], inv[4], total = 0;
#ifndef STRATEGY_TILES
  systolic_orcjit_stats_t s0, s1;
  systolic_orcjit_stats(&s0);
#endif
  per_device(before);
  const uint64_t t0 = now_ns();
  dyn_gemm(MEMREF2D(&A[0][0], rows_a, cols_a, MAX_K),
           MEMREF2D(&B[0][0], rows_b, cols_b, MAX_N),
           MEMREF2D(&C[0][0], rows_c, cols_c, MAX_N), (int64_t)M, (int64_t)N,
           (int64_t)K);
  const uint64_t wall = now_ns() - t0;
  per_device(after);
  for (int d = 0; d < 4; ++d) {
    inv[d] = after[d] - before[d];
    total += inv[d];
  }

  long mismatches = 0, control = 0;
  for (int r = 0; r < MAX_M; ++r)
    for (int c = 0; c < MAX_N; ++c) {
      if (memcmp(&C[r][c], &C_ref[r][c], sizeof(float)) != 0) {
        if (mismatches++ == 0)
          printf("%s: first mismatch C[%d][%d]: systolic %g, reference %g\n", name, r,
                 c, C[r][c], C_ref[r][c]);
      }
      if (memcmp(&C_short[r][c], &C_ref[r][c], sizeof(float)) != 0)
        ++control;
    }
  int ok = mismatches == 0 && (M == 0 || N == 0 || K == 0 || control > 0);

  call_t *rec = ncalls < MAX_CALLS ? &calls[ncalls++] : NULL;
  if (rec) {
    memset(rec, 0, sizeof *rec);
    rec->name = name;
    rec->M = M;
    rec->N = N;
    rec->K = K;
    rec->wall_ms = (double)wall * 1e-6;
    memcpy(rec->invocations, inv, sizeof inv);
  }
#ifndef STRATEGY_TILES
  /* Where the 8x8 and the 4x4s must both run tiles. The default strategy plans one tile of
   * 4 x 4 x 4 for all its tiles: where they run is reported, not required. */
  if (both)
    ok = ok && inv[0] > 0 && inv[1] + inv[2] + inv[3] > 0;
  systolic_orcjit_stats(&s1);
  const int called = s1.calls != s0.calls;
  if (!guard) {
    ok = ok && !called && total == 0;
    printf("%s: M=%d N=%d K=%d: guard fails: runtime %s, %llu invocation(s); control differs "
           "in %ld cell(s); mismatching elements = %ld of %d -> %s\n",
           name, M, N, K, called ? "CALLED" : "not called", total, control, mismatches,
           MAX_M * MAX_N, ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
  }
  systolic_orcjit_call_t c;
  systolic_orcjit_last_call(&c);
  int plan_matches = c.devices == 4 && c.runtime_calls == total;
  unsigned long long planned = 0;
  for (unsigned d = 0; d < c.devices && d < 4; ++d) {
    plan_matches = plan_matches && c.tiles[d] == inv[d];
    planned += c.tiles[d];
  }
  plan_matches = plan_matches && planned == c.regions;
  ok = ok && called && c.ran && c.M == M && c.N == N && c.K == K && c.hit == expect_hit &&
       plan_matches;
  if (rec) {
    rec->hit = c.hit;
    rec->compile_ms = (double)c.compile_ns * 1e-6;
    rec->specialize_ms = (double)c.specialize_ns * 1e-6;
    rec->lower_ms = (double)c.lower_ns * 1e-6;
    rec->jit_ms = (double)c.jit_ns * 1e-6;
    rec->run_ms = (double)c.run_ns * 1e-6;
  }
  printf("%s: M=%d N=%d K=%d: %s; compile %.1f ms (specialize %.1f, lower %.1f, JIT %.1f), "
         "run %.2f ms, call %.2f ms; plan %llu tile(s), makespan %lld cycles;",
         name, M, N, K, c.hit ? "cache hit" : "cache MISS, compiled", (double)c.compile_ns * 1e-6,
         (double)c.specialize_ns * 1e-6, (double)c.lower_ns * 1e-6, (double)c.jit_ns * 1e-6,
         (double)c.run_ns * 1e-6, (double)wall * 1e-6, (unsigned long long)c.regions,
         (long long)c.makespan);
  for (unsigned d = 0; d < c.devices; ++d)
    printf(" @%s plan %llu / ran %llu", c.device[d], (unsigned long long)c.tiles[d],
           d < 4 ? inv[d] : 0ull);
  printf("; control differs in %ld cell(s); mismatching elements = %ld of %d -> %s%s%s\n",
         control, mismatches, MAX_M * MAX_N, ok ? "ok" : "FAIL", c.error[0] ? ": " : "",
         c.error);
#else
  (void)expect_hit;
  (void)both;
  if (!guard)
    ok = ok && total == 0;
  printf("%s: M=%d N=%d K=%d: %s; call %.2f ms; invocations per device %llu %llu %llu %llu; "
         "control differs in %ld cell(s); mismatching elements = %ld of %d -> %s\n",
         name, M, N, K, guard ? "guard holds" : "guard fails", (double)wall * 1e-6, inv[0],
         inv[1], inv[2], inv[3], control, mismatches, MAX_M * MAX_N, ok ? "ok" : "FAIL");
#endif
  return ok ? 0 : 1;
}

static int compare_double(const void *a, const void *b) {
  const double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}

/* Per shape: the first call, and the median and minimum of the others. */
static void summary(void) {
  printf("\nsummary (%s strategy; software runtime model, not FPGA):\n", strategy);
  for (int i = 0; i < ncalls; ++i) {
    int seen = 0;
    for (int j = 0; j < i; ++j)
      seen = seen || strcmp(calls[j].name, calls[i].name) == 0;
    if (seen || calls[i].M == 0 || calls[i].N == 0 || calls[i].K == 0)
      continue;
    double wall[MAX_CALLS], run[MAX_CALLS];
    int n = 0;
    for (int j = i + 1; j < ncalls; ++j)
      if (strcmp(calls[j].name, calls[i].name) == 0) {
        wall[n] = calls[j].wall_ms;
        run[n] = calls[j].run_ms;
        ++n;
      }
    printf("  %-28s %3dx%3dx%3d first call %10.2f ms", calls[i].name, calls[i].M, calls[i].N,
           calls[i].K, calls[i].wall_ms);
#ifndef STRATEGY_TILES
    printf(" (compile %.1f ms: specialize %.1f + lower %.1f + JIT %.1f; run %.2f ms)",
           calls[i].compile_ms, calls[i].specialize_ms, calls[i].lower_ms, calls[i].jit_ms,
           calls[i].run_ms);
#endif
    if (n > 0) {
      qsort(wall, (size_t)n, sizeof wall[0], compare_double);
      qsort(run, (size_t)n, sizeof run[0], compare_double);
      printf("; next %d call(s): median %.2f ms, min %.2f ms", n, wall[n / 2], wall[0]);
#ifndef STRATEGY_TILES
      printf(" (compiled function: median %.2f ms, min %.2f ms)", run[n / 2], run[0]);
#endif
    }
    printf("; invocations per device %llu %llu %llu %llu\n", calls[i].invocations[0],
           calls[i].invocations[1], calls[i].invocations[2], calls[i].invocations[3]);
  }
}

int main(void) {
  int failures = 0, runs = 0;
  /* Sizes that a tile of every array divides, then sizes none does, in buffers described at
   * their full extents. The first call of each compiles it, the others hit the cache. */
  static const struct {
    const char *name;
    int M, N, K, reps, both;
  } shapes[] = {
      {"aligned-64x64x64", 64, 64, 64, 5, 1},
      {"unaligned-257x129x65", 257, 129, 65, 5, 1},
      {"large-unaligned-255x127x63", 255, 127, 63, 2, 1},
      {"unaligned-7x5x9", 7, 5, 9, 3, 0},
      {"unaligned-13x11x6", 13, 11, 6, 2, 0},
      {"smaller-than-a-tile-3x2x1", 3, 2, 1, 2, 0},
  };
  for (size_t s = 0; s < sizeof shapes / sizeof shapes[0]; ++s)
    for (int rep = 0; rep < shapes[s].reps; ++rep, ++runs)
      failures += run(shapes[s].name, shapes[s].M, shapes[s].N, shapes[s].K, MAX_M, MAX_K,
                      MAX_K, MAX_N, MAX_M, MAX_N, 1, rep > 0, shapes[s].both);
  /* A shape compiled before, its buffers described as windows that just hold the run
   * (extents equal to M, N and K): the same compiled function, a hit. */
  failures += run("exact-extents-7x5x9", 7, 5, 9, 7, 9, 9, 5, 7, 5, 1, 1, 0);
  /* 64x64x64 again, after the other shapes: still cached. */
  failures += run("aligned-64x64x64-again", 64, 64, 64, MAX_M, MAX_K, MAX_K, MAX_N, MAX_M,
                  MAX_N, 1, 1, 1);
  /* The test fails (an extent of the run is 0): the nest as written, which runs nothing. */
  failures += run("guard-fails-M-is-0", 0, 5, 9, MAX_M, MAX_K, MAX_K, MAX_N, MAX_M, MAX_N, 0, 0,
                  0);
  failures += run("guard-fails-K-is-0", 7, 5, 0, MAX_M, MAX_K, MAX_K, MAX_N, MAX_M, MAX_N, 0, 0,
                  0);
  runs += 4;

  summary();
  systolic_offload_stats_t rt;
  systolic_offload_stats(&rt);
#ifndef STRATEGY_TILES
  systolic_orcjit_stats_t jit;
  systolic_orcjit_stats(&jit);
  printf("runtime cache: %llu call(s), %llu hit(s), %llu miss(es), %llu refusal(s), %llu "
         "shape(s); compile %.1f ms in all, compiled functions %.1f ms in all\n",
         (unsigned long long)jit.calls, (unsigned long long)jit.hits,
         (unsigned long long)jit.misses, (unsigned long long)jit.refusals,
         (unsigned long long)jit.shapes, (double)jit.compile_ns * 1e-6,
         (double)jit.run_ns * 1e-6);
  if (jit.refusals != 0)
    ++failures;
#endif
  systolic_offload_close();
  printf("runtime backend = %s\n", rt.backend);
  printf("failed invocations = %llu (first rc = %d)\n", rt.failed, rt.first_error);
  printf("failing runs = %d of %d\n", failures, runs);
  const int pass = failures == 0 && rt.failed == 0;
  printf("Verification (%s strategy, %s): %s\n", strategy,
         rt.is_hardware ? "FPGA hardware" : "software runtime model, not FPGA",
         pass ? "PASS" : "FAIL");
  return pass ? 0 : 1;
}
