// REQUIRES: cfront-clang
// Six loops: i,j,k are tile coordinates; ii,jj,kk are point coordinates.
// Spellings and sizes are compile-time inputs, not frontend special cases.
// RUN: %cfront %s -o %t.mlir
// RUN: FileCheck %s --check-prefix=FRONT --input-file=%t.mlir
// RUN: systolic-opt %t.mlir -o /dev/null
// RUN: %cfront -DSPELL=1 %s -o %t.and.mlir
// RUN: FileCheck %s --check-prefix=FRONT --input-file=%t.and.mlir
// RUN: systolic-opt %t.and.mlir -o /dev/null
// RUN: %cfront -DSPELL=2 %s -o %t.ternary.mlir
// RUN: FileCheck %s --check-prefix=FRONT --input-file=%t.ternary.mlir
// RUN: systolic-opt %t.ternary.mlir -o /dev/null
// RUN: %cfront -DSPELL=1 -DM=12 -DN=8 -DK=6 %s -o %t.div.mlir
// RUN: systolic-opt %t.div.mlir -o /dev/null
// RUN: %cfront -DSPELL=2 -DM=2 -DN=1 -DK=2 %s -o %t.small.mlir
// RUN: systolic-opt %t.small.mlir -o /dev/null

#ifndef M
#define M 10
#endif
#ifndef N
#define N 9
#endif
#ifndef K
#define K 7
#endif
#define TM 4
#define TN 4
#define TK 3
#ifndef SPELL
#define SPELL 0
#endif
#define MIN(a,b) ((a) < (b) ? (a) : (b))
#if SPELL == 0
#define CLIP(p,t,s,e) p < MIN(t + s, e)
#elif SPELL == 1
#define CLIP(p,t,s,e) ((t + s > p) && (p < e))
#else
// Inclusive bounds and commuting + in the selected branch, counter right.
#define CLIP(p,t,s,e) ((t + (s - 1) >= (e - 1) ? (e - 1) : (s - 1) + t) >= p)
#endif

void tiled(float A[restrict M][K], float B[restrict K][N], float C[restrict M][N]) {
  for (int i = 0; i < M; i += TM)
    for (int j = 0; j < N; j = j + TN)
      for (int k = 0; k < K; k += TK)
        for (int ii = i; CLIP(ii, i, TM, M); ++ii)
          for (int jj = j; CLIP(jj, j, TN, N); jj++)
            for (int kk = k; CLIP(kk, k, TK, K); kk = kk + 1)
              C[ii][jj] += A[ii][kk] * B[kk][jj];
}
// FRONT-LABEL: func.func @tiled(
// FRONT: affine.for %i = 0 to 10 step 4
// FRONT-NEXT: affine.for %j = 0 to 9 step 4
// FRONT-NEXT: affine.for %k = 0 to 7 step 3
// FRONT-NEXT: affine.for %ii = affine_map<(d0) -> (0 + d0 * 1)>(%i) to min affine_map<(d0) -> (4 + d0 * 1, 10)>(%i)
// FRONT-NEXT: affine.for %jj = {{.*}} to min affine_map<(d0) -> (4 + d0 * 1, 9)>(%j)
// FRONT-NEXT: affine.for %kk = {{.*}} to min affine_map<(d0) -> (3 + d0 * 1, 7)>(%k)
// FRONT: arith.mulf
// FRONT-NEXT: {{.*}}arith.addf
// FRONT-NEXT: affine.store
