/*
 * systolic_orcjit.h -- EXPERIMENTAL (branch feat/dynamic-orcjit-hetero): the runtime of
 * --systolic-lower-from-records="... dynamic-strategy=orcjit-hetero"
 * (include/Systolic/DynamicGemmJit.h).
 *
 * A program compiled with that strategy calls systolic_orcjit_hetero_gemm where a GEMM whose
 * extents are values of the run passes its run-time test, with the template the compiler
 * embedded. For each (template, M, N, K) not seen before, the runtime:
 *
 *   1. copies the template and makes M, N and K constants of the run's values;
 *   2. replaces the copy of the nest by the static lowering's plan over the template's
 *      systolic.device fleet (planMatmulTiles: the binary-search decomposition over the
 *      1x8x8 + 3x4x4 arrays, its tiles proven an exact partition of the M x N x K box) and
 *      its tiles;
 *   3. lowers that to the FPGA runtime's calls (--lower-systolic-matmul-tile-to-fpga) and to
 *      the LLVM dialect (--systolic-runtime-to-llvm), and compiles it with MLIR's
 *      ExecutionEngine (ORC JIT), code generation at -O0;
 *
 * caches the compiled function, and runs it. A shape seen before runs the cached function.
 *
 * The compiled code calls the FPGA runtime the program is linked with (fpga_* of
 * runtime/fpga_matmul_tiled.h, or runtime/offload/soft_runtime.c, the software model),
 * found by name in the program: link it with -rdynamic (or export those symbols otherwise).
 * memrefCopy comes from MLIR's mlir_c_runner_utils.
 *
 * One mutex guards the cache; compilation happens under it. systolic_orcjit_last_call
 * describes the last call of the process, whichever thread made it.
 */
#ifndef SYSTOLIC_ORCJIT_H
#define SYSTOLIC_ORCJIT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__)
#define SYSTOLIC_ORCJIT_EXPORT __attribute__((visibility("default")))
#else
#define SYSTOLIC_ORCJIT_EXPORT
#endif

/* MLIR's descriptors of a memref<?x?xf32> and of a memref<?xi8>, as its C interface
 * (llvm.emit_c_interface) passes them: by pointer. */
typedef struct {
  float *allocated;
  float *aligned;
  int64_t offset;
  int64_t sizes[2];
  int64_t strides[2];
} systolic_orcjit_memref_f32_2d;

typedef struct {
  int8_t *allocated;
  int8_t *aligned;
  int64_t offset;
  int64_t sizes[1];
  int64_t strides[1];
} systolic_orcjit_memref_i8_1d;

/* The entry point of the compiled program (its C interface): C += A * B over the
 * M x N x K box, for i < M, j < N, k < K of the views A, B and C. Called only where the
 * run-time test holds (M, N, K >= 1, the record's guard, every view large enough).
 * Returns 0 when it ran the GEMM, and non-zero, having written nothing, when it did not
 * (the template could not be compiled for this shape; the reason is in
 * systolic_orcjit_last_call): the program then runs the nest as written. */
SYSTOLIC_ORCJIT_EXPORT int32_t _mlir_ciface_systolic_orcjit_hetero_gemm(
    systolic_orcjit_memref_f32_2d *A, systolic_orcjit_memref_f32_2d *B,
    systolic_orcjit_memref_f32_2d *C, int64_t M, int64_t N, int64_t K,
    systolic_orcjit_memref_i8_1d *templ);

enum { SYSTOLIC_ORCJIT_MAX_DEVICES = 8, SYSTOLIC_ORCJIT_ERROR_BYTES = 512 };

/* The last call of the process. */
typedef struct {
  int64_t M, N, K;
  int hit;                     /* 1: the shape was compiled by an earlier call */
  int ran;                     /* 1: the GEMM ran; 0: refused, nothing written */
  /* This call's compilation, 0 on a hit: the specialization (steps 1-2: the plan and the
   * tiles), the lowering (step 3 to the LLVM dialect), the JIT (translation to LLVM IR and
   * code generation, through the lookup of the function), and the three together. */
  uint64_t specialize_ns, lower_ns, jit_ns, compile_ns;
  uint64_t run_ns;             /* the compiled function, from call to return */
  /* The shape's plan: its tiles (one invocation of a device each), its predicted
   * makespan in cycles, its output blocks, and the tiles of each device of the fleet. */
  uint64_t regions;
  int64_t makespan;
  uint64_t blocks;
  uint64_t runtime_calls;      /* calls of the FPGA runtime the compiled function makes */
  unsigned devices;
  char device[SYSTOLIC_ORCJIT_MAX_DEVICES][32];
  uint64_t tiles[SYSTOLIC_ORCJIT_MAX_DEVICES];
  char error[SYSTOLIC_ORCJIT_ERROR_BYTES]; /* why it did not run, or empty */
} systolic_orcjit_call_t;

SYSTOLIC_ORCJIT_EXPORT void systolic_orcjit_last_call(systolic_orcjit_call_t *out);

/* Since the start of the process (or the last reset). */
typedef struct {
  uint64_t calls, hits, misses, refusals;
  uint64_t shapes;             /* shapes in the cache, compiled or refused */
  uint64_t compile_ns;         /* all compilations */
  uint64_t run_ns;             /* all runs of compiled functions */
} systolic_orcjit_stats_t;

SYSTOLIC_ORCJIT_EXPORT void systolic_orcjit_stats(systolic_orcjit_stats_t *out);

/* Drops every compiled shape and zeroes the counters. Not while a call runs. */
SYSTOLIC_ORCJIT_EXPORT void systolic_orcjit_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* SYSTOLIC_ORCJIT_H */
