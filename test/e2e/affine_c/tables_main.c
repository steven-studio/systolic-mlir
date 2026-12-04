/*
 * tables_main.c -- numerical check of tables_ksquared.mlir (run_tables.sh).
 *
 * The compiled kernel against the same loop nest written in C, every element
 * of C compared bit for bit (memcmp). Small integers: exact in binary32 in any
 * summation order, so the comparison is of which elements were read, not of
 * the order of the sums. A control: the same loops with B[k][j] in place of
 * B[k * k][j] must differ from the reference, or the data would not tell the
 * two apart. The runtime calls go to runtime/offload/soft_runtime.c (a
 * software model, NOT the FPGA); the verdict line says so.
 */

#include "systolic_offload.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MEMREF2D(p, rows, cols)                                               \
  (p), (p), (int64_t)0, (int64_t)(rows), (int64_t)(cols), (int64_t)(cols),     \
      (int64_t)1

void k_squared(float *, float *, int64_t, int64_t, int64_t, int64_t, int64_t,
               float *, float *, int64_t, int64_t, int64_t, int64_t, int64_t,
               float *, float *, int64_t, int64_t, int64_t, int64_t, int64_t);

static float A[4][4], B[12][4], C[4][4], C_ref[4][4], C_affine[4][4];

int main(void) {
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 4; ++c)
      A[r][c] = (float)((r * 3 + c * 5) % 7 - 3);
  for (int r = 0; r < 12; ++r)
    for (int c = 0; c < 4; ++c)
      B[r][c] = (float)((r * r + r * 2 + c * 7) % 11 - 5);
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 4; ++c)
      C[r][c] = C_ref[r][c] = C_affine[r][c] = (float)((r + c) % 3 - 1);

  /* tables_ksquared.mlir's loops, in C; and the control. */
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j)
      for (int k = 0; k < 4; ++k) {
        C_ref[i][j] += A[i][k] * B[k * k][j];
        C_affine[i][j] += A[i][k] * B[k][j];
      }

  k_squared(MEMREF2D(&A[0][0], 4, 4), MEMREF2D(&B[0][0], 12, 4),
            MEMREF2D(&C[0][0], 4, 4));

  systolic_offload_stats_t rt;
  systolic_offload_stats(&rt);
  systolic_offload_close();

  long mismatches = 0, control = 0;
  unsigned long long invocations = 0;
  for (int d = 0; d < 4; ++d)
    invocations += rt.per_device[d];
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 4; ++c) {
      if (memcmp(&C[r][c], &C_ref[r][c], sizeof(float)) != 0) {
        if (mismatches++ == 0)
          printf("first mismatch C[%d][%d]: systolic %g, reference %g\n", r,
                 c, C[r][c], C_ref[r][c]);
      }
      if (memcmp(&C_affine[r][c], &C_ref[r][c], sizeof(float)) != 0)
        ++control;
    }

  printf("invocations = %llu\n", invocations);
  printf("runtime backend = %s\n", rt.backend);
  printf("failed invocations = %llu (first rc = %d)\n", rt.failed,
         rt.first_error);
  printf("control (B[k][j] against the reference) = %ld of 16 differ\n",
         control);
  printf("mismatching elements = %ld of 16\n", mismatches);
  const int pass = mismatches == 0 && rt.failed == 0 && control > 0 &&
                   invocations > 0;
  printf("Verification (%s): %s\n",
         rt.is_hardware ? "FPGA hardware" : "software runtime model, not FPGA",
         pass ? "PASS" : "FAIL");
  return pass ? 0 : 1;
}
