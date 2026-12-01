void __systolic_cc_gemm_executed(int);
#line 1 "/home/steven-studio/work/systolic-mlir/cosmic_test.c"
#include <stdio.h>
#include <string.h>

#define M 16
#define N 16
#define K 16

/* ============================================================
 * Ordinary C function: should stay on CPU
 * ============================================================ */

void print_welcome(void) {
    printf("=================================\n");
    printf("  COSMIC MATRIX BLASTER 9000\n");
    printf("=================================\n");
}

/* ============================================================
 * GEMM: target for MLIR -> FPGA
 * ============================================================ */


void cosmic_matrix_blaster(
    float A[restrict M][K],
    float B[restrict K][N],
    float C[restrict M][N]
);
#line 22 "/home/steven-studio/work/systolic-mlir/cosmic_test.c"
void cosmic_matrix_blaster__systolic_reference(
    float A[restrict M][K],
    float B[restrict K][N],
    float C[restrict M][N]
) {
    { for (int i = 0; i < M; ++i) {
        for (int j = 0; j < N; ++j) {
            for (int k = 0; k < K; ++k) {
                C[i][j] += A[i][k] * B[k][j];
            }
        }
    } __systolic_cc_gemm_executed(0); }
}

/* ============================================================
 * CPU reference: deliberately not written as a GEMM pattern
 * ============================================================ */

static float multiply_on_cpu(float a, float b) {
    return a * b;
}

void verify_on_cpu(
    float A[M][K],
    float B[K][N],
    float C[M][N]
) {
    for (int i = 0; i < M; ++i) {
        for (int j = 0; j < N; ++j) {
            for (int k = 0; k < K; ++k) {
                C[i][j] += multiply_on_cpu(A[i][k], B[k][j]);
            }
        }
    }
}

/* ============================================================
 * Main: should stay on CPU
 * ============================================================ */

int main(void) {
    static float A[M][K];
    static float B[K][N];
    static float C[M][N];
    static float C_ref[M][N];

    print_welcome();

    /* Initialize A */
    for (int i = 0; i < M; ++i) {
        for (int k = 0; k < K; ++k) {
            A[i][k] = (float)((i + k) % 5 - 2);
        }
    }

    /* Initialize B */
    for (int k = 0; k < K; ++k) {
        for (int j = 0; j < N; ++j) {
            B[k][j] = (float)((k * 2 + j) % 7 - 3);
        }
    }

    /* Initialize C with nonzero values */
    for (int i = 0; i < M; ++i) {
        for (int j = 0; j < N; ++j) {
            C[i][j] = (float)((i + j) % 3);
            C_ref[i][j] = C[i][j];
        }
    }

    printf("[MAIN] Calling cosmic_matrix_blaster...\n");

    cosmic_matrix_blaster(A, B, C);

    printf("[MAIN] Kernel returned.\n");

    verify_on_cpu(A, B, C_ref);

    int mismatches = 0;

    for (int i = 0; i < M; ++i) {
        for (int j = 0; j < N; ++j) {
            if (memcmp(&C[i][j], &C_ref[i][j], sizeof(float)) != 0) {
                ++mismatches;
            }
        }
    }

    printf("[MAIN] Mismatches: %d\n", mismatches);

    if (mismatches == 0) {
        printf("[MAIN] PASS!\n");
        return 0;
    }

    printf("[MAIN] FAIL!\n");
    return 1;
}
