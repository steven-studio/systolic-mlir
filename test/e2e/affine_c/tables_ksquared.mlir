// tables_ksquared.mlir -- a GEMM whose view of B has no affine closed form, for
// run_tables.sh: C[i][j] += A[i][k] * B[k * k][j], M = N = K = 4 (64 iterations).
// gemm-opt's record of it is VERIFIED_NOT_MAPPED only for that view, and the lowering takes
// the operands by tables of the nest's own addresses. B has 12 rows, of which the nest reads
// rows 0, 1, 4 and 9; tables_main.c checks every element of C against the same loops in C.
func.func @k_squared(%A: memref<4x4xf32> {llvm.noalias},
                     %B: memref<12x4xf32> {llvm.noalias},
                     %C: memref<4x4xf32> {llvm.noalias}) {
  affine.for %i = 0 to 4 {
    affine.for %j = 0 to 4 {
      affine.for %k = 0 to 4 {
        %kk = arith.muli %k, %k : index
        %c = affine.load %C[%i, %j] : memref<4x4xf32>
        %a = affine.load %A[%i, %k] : memref<4x4xf32>
        %b = memref.load %B[%kk, %j] : memref<12x4xf32>
        %p = arith.mulf %a, %b fastmath<reassoc> : f32
        %s = arith.addf %c, %p fastmath<reassoc> : f32
        affine.store %s, %C[%i, %j] : memref<4x4xf32>
      }
    }
  }
  return
}
