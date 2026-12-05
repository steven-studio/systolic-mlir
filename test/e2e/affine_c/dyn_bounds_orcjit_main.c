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
 * runtime ran the GEMM; the call was a cache hit exactly when the shape was compiled before in
 * this process; the plan's tiles on each device equal the invocations of that device the
 * runtime counted (devices in the fleet's order: @acc_8x8_0 is device 0, @acc_4x4_0..2 are
 * devices 1..3); and at 64x64x64, 257x129x65 and 255x127x63 the 8x8 and the 4x4s both ran
 * tiles. Runs where the test fails (an extent of 0) take the nest as written: no call of the
 * runtime, no invocation. With either strategy, a call fails if any invocation it made failed.
 *
 * Times: the wall time of each call of the kernel (clock_gettime, CLOCK_MONOTONIC), and, from
 * the runtime, the compilation of a new shape (specialization, lowering, JIT) and the run of
 * the compiled function.
 *
 * The runtime behind fpga_matmul_tiled_auto_scheduled is chosen at link time
 * (runtime/offload/systolic_offload.h), and the verdict names the one systolic_offload_stats()
 * reports:
 *   - runtime/offload/soft_runtime.c (run_dyn_bounds_orcjit.sh): the software model, NOT the
 *     FPGA; a run time is the model's, which computes every tile on the CPU;
 *   - runtime/offload/board_stats.c and libsystolic_fpga_runtime, with -DBOARD_RUNTIME
 *     (run_dyn_bounds_orcjit_board.sh): the FPGA, over DPTI. Per call, also the runtime's own
 *     clock of the call's invocations (fpga_runtime_stats_t: the MEM_WRITE of the operand
 *     slab, the settle pause, the descriptor, the result), and the configuration it read.
 *
 * Usage: the program [NAME...] runs the runs named (default: every run, in the order below;
 * an unknown name lists them). Each call of the kernel runs under a watchdog of
 * DYN_GEMM_CALL_TIMEOUT_S seconds (default 600; 0: none): past it the program names the call,
 * says FAIL and exits with 124, so that a hang of the FPGA or of the link stops the run
 * instead of stalling it.
 */

/* clock_gettime and sigaction under -std=c11. */
#define _POSIX_C_SOURCE 199309L

#include "systolic_offload.h"
#ifndef STRATEGY_TILES
#include "systolic_orcjit.h"
#endif
#ifdef BOARD_RUNTIME
#include "fpga_matmul_tiled.h"
#endif

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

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

/* "FPGA hardware" or "software runtime model, not FPGA", from systolic_offload_stats(). */
static const char *backend_label;

static uint64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

/* The watchdog of one call: SIGALRM after DYN_GEMM_CALL_TIMEOUT_S seconds writes the message
 * prepared for the call (async-signal-safe: write and _exit only) and ends the program. */
static unsigned watchdog_s = 600;
static char watchdog_msg[512];
static size_t watchdog_len;

static void on_watchdog(int sig) {
  (void)sig;
  ssize_t ignored = write(STDOUT_FILENO, watchdog_msg, watchdog_len);
  ignored = write(STDERR_FILENO, watchdog_msg, watchdog_len);
  (void)ignored;
  _exit(124);
}

static void arm_watchdog(const char *name, int M, int N, int K) {
  if (watchdog_s == 0)
    return;
  int n = snprintf(watchdog_msg, sizeof watchdog_msg,
                   "TIMEOUT: %s: M=%d N=%d K=%d did not return within %u s "
                   "(DYN_GEMM_CALL_TIMEOUT_S); the run stops here\n"
                   "Verification (%s strategy, %s): FAIL\n",
                   name, M, N, K, watchdog_s, strategy, backend_label);
  watchdog_len = n < 0 ? 0 : (size_t)n < sizeof watchdog_msg ? (size_t)n
                                                              : sizeof watchdog_msg - 1;
  /* What was printed before reaches the output before a watchdog's _exit could drop it. */
  fflush(stdout);
  fflush(stderr);
  alarm(watchdog_s);
}

#ifndef STRATEGY_TILES
/* The shapes this process compiled: a call expects a cache hit exactly when its shape is
 * among them. */
static int compiled[MAX_CALLS][3], ncompiled;

static int was_compiled(int M, int N, int K) {
  for (int i = 0; i < ncompiled; ++i)
    if (compiled[i][0] == M && compiled[i][1] == N && compiled[i][2] == K)
      return 1;
  return 0;
}
#endif

/* What one call measured, for the summary. */
typedef struct {
  const char *name;
  int M, N, K, hit;
  double wall_ms, compile_ms, specialize_ms, lower_ms, jit_ms, run_ms;
  double link_ms; /* the FPGA runtime's own clock of the call's invocations (board) */
  unsigned long long invocations[4];
} call_t;

static call_t calls[MAX_CALLS];
static int ncalls;

/* One call of the kernel. rows_a ... are the extents the buffers are described with;
 * `guard` says whether the run-time test holds, `both` whether the 8x8 and the 4x4s must both
 * run tiles. Returns 0 on success. */
static int run(const char *name, int M, int N, int K, int rows_a, int cols_a, int rows_b,
               int cols_b, int rows_c, int cols_c, int guard, int both) {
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

  unsigned long long inv[4], total = 0;
  systolic_offload_stats_t r0, r1;
#ifndef STRATEGY_TILES
  const int expect_hit = was_compiled(M, N, K);
  systolic_orcjit_stats_t s0, s1;
  systolic_orcjit_stats(&s0);
#endif
#ifdef BOARD_RUNTIME
  fpga_runtime_stats_t f0, f1;
  fpga_runtime_get_stats(&f0);
#endif
  systolic_offload_stats(&r0);
  arm_watchdog(name, M, N, K);
  const uint64_t t0 = now_ns();
  dyn_gemm(MEMREF2D(&A[0][0], rows_a, cols_a, MAX_K),
           MEMREF2D(&B[0][0], rows_b, cols_b, MAX_N),
           MEMREF2D(&C[0][0], rows_c, cols_c, MAX_N), (int64_t)M, (int64_t)N,
           (int64_t)K);
  const uint64_t wall = now_ns() - t0;
  alarm(0);
  systolic_offload_stats(&r1);
#ifdef BOARD_RUNTIME
  fpga_runtime_get_stats(&f1);
#endif
  for (int d = 0; d < 4; ++d) {
    inv[d] = r1.per_device[d] - r0.per_device[d];
    total += inv[d];
  }
  const unsigned long long failed = r1.failed - r0.failed;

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
  int ok = mismatches == 0 && failed == 0 && (M == 0 || N == 0 || K == 0 || control > 0);
  if (failed)
    printf("%s: %llu invocation(s) of this call failed (first rc of the run = %d)\n", name,
           failed, r1.first_error);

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
#ifdef BOARD_RUNTIME
  /* The runtime's clock of this call's invocations, from the first byte of each MEM_WRITE to
   * the last byte of its result; the rest of the call is the host's. */
  {
    const unsigned long long n = f1.invocations - f0.invocations;
    const double link = (double)(f1.ns_total - f0.ns_total) * 1e-6;
    const double per = n ? 1.0 / (double)n : 0.0;
    if (rec)
      rec->link_ms = link;
    printf("%s: FPGA link: %llu invocation(s) in %.2f ms, per invocation %.3f ms (MEM_WRITE "
           "%.3f, settle %.3f, descriptor %.3f, result %.3f); %llu B to the FPGA, %llu B back; "
           "host %.2f ms of the call's %.2f ms\n",
           name, n, link, link * per, (double)(f1.ns_mem_write - f0.ns_mem_write) * 1e-6 * per,
           (double)(f1.ns_settle - f0.ns_settle) * 1e-6 * per,
           (double)(f1.ns_submit - f0.ns_submit) * 1e-6 * per,
           (double)(f1.ns_read - f0.ns_read) * 1e-6 * per, f1.bytes_to_fpga - f0.bytes_to_fpga,
           f1.bytes_from_fpga - f0.bytes_from_fpga, (double)wall * 1e-6 - link,
           (double)wall * 1e-6);
  }
#endif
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
  if (called && c.ran && !was_compiled(M, N, K) && ncompiled < MAX_CALLS) {
    compiled[ncompiled][0] = M;
    compiled[ncompiled][1] = N;
    compiled[ncompiled][2] = K;
    ++ncompiled;
  }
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
  printf("\nsummary (%s strategy; %s):\n", strategy, backend_label);
  for (int i = 0; i < ncalls; ++i) {
    int seen = 0;
    for (int j = 0; j < i; ++j)
      seen = seen || strcmp(calls[j].name, calls[i].name) == 0;
    if (seen || calls[i].M == 0 || calls[i].N == 0 || calls[i].K == 0)
      continue;
    double wall[MAX_CALLS], run[MAX_CALLS], link_ms[MAX_CALLS];
    int n = 0;
    for (int j = i + 1; j < ncalls; ++j)
      if (strcmp(calls[j].name, calls[i].name) == 0) {
        wall[n] = calls[j].wall_ms;
        run[n] = calls[j].run_ms;
        link_ms[n] = calls[j].link_ms;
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
      qsort(link_ms, (size_t)n, sizeof link_ms[0], compare_double);
      printf("; next %d call(s): median %.2f ms, min %.2f ms", n, wall[n / 2], wall[0]);
#ifndef STRATEGY_TILES
      printf(" (compiled function: median %.2f ms, min %.2f ms)", run[n / 2], run[0]);
#endif
#ifdef BOARD_RUNTIME
      printf(" (FPGA link: median %.2f ms)", link_ms[n / 2]);
#endif
    }
    printf("; invocations per device %llu %llu %llu %llu\n", calls[i].invocations[0],
           calls[i].invocations[1], calls[i].invocations[2], calls[i].invocations[3]);
  }
}

/* Every run, in order. Sizes that a tile of every array divides, then sizes none does, in
 * buffers described at their full extents (rows_a ... 0); the first call of each compiles it,
 * the others hit the cache. */
static const struct {
  const char *name;
  int M, N, K, reps, both, guard;
  int rows_a, cols_a, rows_b, cols_b, rows_c, cols_c;
} runs_table[] = {
    {"aligned-64x64x64", 64, 64, 64, 5, 1, 1, 0, 0, 0, 0, 0, 0},
    {"unaligned-257x129x65", 257, 129, 65, 5, 1, 1, 0, 0, 0, 0, 0, 0},
    {"large-unaligned-255x127x63", 255, 127, 63, 2, 1, 1, 0, 0, 0, 0, 0, 0},
    {"unaligned-7x5x9", 7, 5, 9, 3, 0, 1, 0, 0, 0, 0, 0, 0},
    {"unaligned-13x11x6", 13, 11, 6, 2, 0, 1, 0, 0, 0, 0, 0, 0},
    {"smaller-than-a-tile-3x2x1", 3, 2, 1, 2, 0, 1, 0, 0, 0, 0, 0, 0},
    /* A shape compiled before, its buffers described as windows that just hold the run
     * (extents equal to M, N and K): the same compiled function, a hit. */
    {"exact-extents-7x5x9", 7, 5, 9, 1, 0, 1, 7, 9, 9, 5, 7, 5},
    /* 64x64x64 again, after the other shapes: still cached. */
    {"aligned-64x64x64-again", 64, 64, 64, 1, 1, 1, 0, 0, 0, 0, 0, 0},
    /* The test fails (an extent of the run is 0): the nest as written, which runs nothing. */
    {"guard-fails-M-is-0", 0, 5, 9, 1, 0, 0, 0, 0, 0, 0, 0, 0},
    {"guard-fails-K-is-0", 7, 5, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0},
};
enum { NRUNS = sizeof runs_table / sizeof runs_table[0] };

int main(int argc, char **argv) {
  /* Line by line, so that a long run on the board shows its progress. */
  setvbuf(stdout, NULL, _IOLBF, 0);

  int selected[NRUNS];
  for (int r = 0; r < NRUNS; ++r)
    selected[r] = argc < 2;
  for (int a = 1; a < argc; ++a) {
    int found = 0;
    for (int r = 0; r < NRUNS; ++r)
      if (strcmp(argv[a], runs_table[r].name) == 0)
        selected[r] = found = 1;
    if (!found) {
      fprintf(stderr, "unknown run '%s'; the runs are:", argv[a]);
      for (int r = 0; r < NRUNS; ++r)
        fprintf(stderr, " %s", runs_table[r].name);
      fprintf(stderr, "\n");
      return 2;
    }
  }
  const char *s = getenv("DYN_GEMM_CALL_TIMEOUT_S");
  if (s) {
    char *end = NULL;
    const long t = strtol(s, &end, 10);
    if (!*s || !end || *end || t < 0 || t > 86400) {
      fprintf(stderr, "DYN_GEMM_CALL_TIMEOUT_S='%s': expected 0..86400 seconds\n", s);
      return 2;
    }
    watchdog_s = (unsigned)t;
  }
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_watchdog;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGALRM, &sa, NULL);

  systolic_offload_stats_t rt;
  systolic_offload_stats(&rt);
  backend_label = rt.is_hardware ? "FPGA hardware" : "software runtime model, not FPGA";
#ifdef BOARD_RUNTIME
  {
    fpga_runtime_config_t cfg;
    const int rc = fpga_runtime_get_config(&cfg);
    printf("configuration: K_MAX_8X8 = %u, K_MAX_4X4 = %u, %u-byte operand slab, "
           "COMPLETION_HEADER = %u (%s)%s%s\n"
           "  (the host's configuration: the FPGA does not report what it holds)\n",
           cfg.k_max_8x8, cfg.k_max_4x4, cfg.slab_bytes, cfg.completion_header, cfg.source,
           rc ? ": INVALID: " : "", rc ? cfg.error : "");
    if (rc)
      return 2;
  }
#endif
  printf("watchdog: %u s per call of the kernel%s\n", watchdog_s,
         watchdog_s ? "" : " (none)");

  int failures = 0, runs = 0;
  for (int r = 0; r < NRUNS; ++r) {
    if (!selected[r])
      continue;
    for (int rep = 0; rep < runs_table[r].reps; ++rep, ++runs) {
      const int full = runs_table[r].rows_a == 0;
      failures += run(runs_table[r].name, runs_table[r].M, runs_table[r].N, runs_table[r].K,
                      full ? MAX_M : runs_table[r].rows_a, full ? MAX_K : runs_table[r].cols_a,
                      full ? MAX_K : runs_table[r].rows_b, full ? MAX_N : runs_table[r].cols_b,
                      full ? MAX_M : runs_table[r].rows_c, full ? MAX_N : runs_table[r].cols_c,
                      runs_table[r].guard, runs_table[r].both);
    }
  }

  summary();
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
#ifdef BOARD_RUNTIME
  {
    fpga_runtime_stats_t f;
    fpga_runtime_get_stats(&f);
    printf("FPGA link, whole run: %llu invocation(s), %.1f ms in all; per invocation mean "
           "%.3f ms, min %.3f ms, max %.3f ms; %llu B to the FPGA, %llu B back\n",
           f.invocations, (double)f.ns_total * 1e-6,
           f.invocations ? (double)f.ns_total * 1e-6 / (double)f.invocations : 0.0,
           (double)f.ns_min * 1e-6, (double)f.ns_max * 1e-6, f.bytes_to_fpga,
           f.bytes_from_fpga);
  }
#endif
  systolic_offload_close();
  printf("runtime backend = %s\n", rt.backend);
  printf("failed invocations = %llu (first rc = %d)\n", rt.failed, rt.first_error);
  printf("failing runs = %d of %d\n", failures, runs);
  const int pass = failures == 0 && rt.failed == 0 && runs > 0;
  printf("Verification (%s strategy, %s): %s\n", strategy, backend_label,
         pass ? "PASS" : "FAIL");
  return pass ? 0 : 1;
}
