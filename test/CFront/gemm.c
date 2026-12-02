// REQUIRES: cfront-clang
//
// The C GEMM through the C front end, into MLIR the LLVM/MLIR 24 tools verify.
// This is the front end by itself: it knows nothing of matrix multiplication,
// and what it writes is what gemm-opt reads. Which nest is a GEMM is
// gemm-opt's to say, and the lowering from its record is the backend's; both
// are the driver's tests (test/SystolicCC) and the pass's
// (test/Systolic/lower_from_records*.mlir, affine_to_fpga_pipeline.mlir, whose
// nest is this one at 16 x 16 x 16).
//
// Two sizes: 16 x 16 x 16, whose IR is checked line by line below, and
// 20 x 12 x 40, with extents that are no multiple of an array's.
//
// RUN: %cfront %s -DM=16 -DN=16 -DK=16 -o %t.mlir
// RUN: FileCheck %s --check-prefix=IR --input-file=%t.mlir
// RUN: systolic-opt %t.mlir -o /dev/null
// RUN: %cfront %s -DM=20 -DN=12 -DK=40 -o %t.edge.mlir
// RUN: systolic-opt %t.edge.mlir -o /dev/null

void gemm(float A[restrict M][K], float B[restrict K][N],
          float C[restrict M][N]) {
  for (int i = 0; i < M; ++i)
    for (int j = 0; j < N; ++j)
      for (int k = 0; k < K; ++k)
        C[i][j] += A[i][k] * B[k][j];
}

// What the front end emits: C's adjusted parameter types (float (*restrict)[K])
// as memref<?xKxf32> {llvm.noalias}, the loops as affine.for over their
// static bounds, and C[i][j] += A[i][k] * B[k][j] as C defines it:
// C[i][j] = C[i][j] + (A[i][k] * B[k][j]), C[i][j] read once.
//
// IR:      func.func @gemm(%A: memref<?x16xf32> {llvm.noalias} loc("gemm.c":20:11), %B: memref<?x16xf32> {llvm.noalias} loc("gemm.c":20:{{[0-9]+}}), %C: memref<?x16xf32> {llvm.noalias} loc("gemm.c":21:11))
// IR-NEXT:   affine.for %i = 0 to 16 {
// IR-NEXT:     affine.for %j = 0 to 16 {
// IR-NEXT:       affine.for %k = 0 to 16 {
// IR-NEXT:         %[[C:.*]] = affine.load %C[%i, %j] : memref<?x16xf32> loc("gemm.c":25:9)
// IR-NEXT:         %[[A:.*]] = affine.load %A[%i, %k] : memref<?x16xf32> loc("gemm.c":25:20)
// IR-NEXT:         %[[B:.*]] = affine.load %B[%k, %j] : memref<?x16xf32> loc("gemm.c":25:30)
// IR-NEXT:         %[[P:.*]] = arith.mulf %[[A]], %[[B]] : f32
// IR-NEXT:         %[[S:.*]] = arith.addf %[[C]], %[[P]] : f32
// IR-NEXT:         affine.store %[[S]], %C[%i, %j] : memref<?x16xf32> loc("gemm.c":25:9)
// IR-NEXT:       } loc("gemm.c":24:7)
// IR-NEXT:     } loc("gemm.c":23:5)
// IR-NEXT:   } loc("gemm.c":22:3)
// IR-NEXT:   func.return
