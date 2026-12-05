// dyn_bounds.mlir -- a GEMM whose extents are values of the run, for run_dyn_bounds.sh:
// C[i][j] += A[i][k] * B[k][j] for i < %M, j < %N, k < %K, over memrefs whose types leave
// every extent open. gemm-opt's checkers verify it over a small scope (M, N, K and every
// extent in [1, 2]); its record proves, at every value of the index width, under which
// runtime guard every access is inside its root. The lowering runs tiles of 4 x 4 x 4 where
// that guard holds, whatever the sizes, the nest itself over what the tiles leave, and the
// nest as written elsewhere; dyn_bounds_main.c checks every element of C against the same
// loops in C, at sizes far outside the checkers' scope (M=257, N=129, K=65 among them).
func.func @dyn_gemm(%A: memref<?x?xf32> {llvm.noalias}, %B: memref<?x?xf32> {llvm.noalias},
                    %C: memref<?x?xf32> {llvm.noalias}, %M: index, %N: index, %K: index) {
  %c0 = arith.constant 0 : index
  %c1 = arith.constant 1 : index
  scf.for %i = %c0 to %M step %c1 {
    scf.for %j = %c0 to %N step %c1 {
      scf.for %k = %c0 to %K step %c1 {
        %c = memref.load %C[%i, %j] : memref<?x?xf32>
        %a = memref.load %A[%i, %k] : memref<?x?xf32>
        %b = memref.load %B[%k, %j] : memref<?x?xf32>
        %p = arith.mulf %a, %b fastmath<reassoc> : f32
        %s = arith.addf %c, %p fastmath<reassoc> : f32
        memref.store %s, %C[%i, %j] : memref<?x?xf32>
      }
    }
  }
  return
}
