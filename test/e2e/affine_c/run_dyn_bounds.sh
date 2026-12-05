#!/usr/bin/env bash
#
# run_dyn_bounds.sh -- a GEMM whose extents are values of the run
# (dyn_bounds.mlir: C[i][j] += A[i][k] * B[k][j] for i < %M, j < %N, k < %K over
# memref<?x?xf32>) through the same compiler stages as run_tables.sh, checked
# bit for bit, element by element, against the same loops in C
# (dyn_bounds_main.c) at sizes of the run that no tile divides (M=7, N=5, K=9
# and M=13, N=11, K=6 among them), and at runs outside the record's scope.
#
# gemm-opt's checkers verify the nest over a small scope (M, N, K and every
# extent in [1, 2]); the scope bounds no run. Its record proves with the solver,
# at every value of the index width, under which runtime guard every access is
# inside its root; the systolic target (the first layer) accepts the contract;
# systolic-opt (the second layer) compares each level's upper bound with the
# nest's own SSA value and emits tiles of 4 x 4 x 4 under a run-time test of
# that guard alone (M >= 1, extent >= M, ...), with no range of the sizes. The
# harness runs sizes far outside the checkers' scope (M=257, N=129, K=65) and
# counts the tiles: such a run must not fall back to the nest. The script fails
# unless both layers say so, the output has a tile and a test and no upper
# bound on a size, and a record whose level names another argument is refused
# by the second layer.
#
# The runtime is the software model (runtime/offload/soft_runtime.c), NOT the
# FPGA. Artifacts: build/test-output/affine_c_gemm/dyn_bounds (OUT= overrides).
# Exit 0 on PASS. Environment as for run_tables.sh (BUILD, GEMM_OPT, LLVM_BUILD,
# CLANG).

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
LLVM_BUILD="${LLVM_BUILD:-$HOME/work/llvm-project/build}"
CLANG="${CLANG:-$(command -v clang-18 || command -v clang)}"
BUILD="${BUILD:-$ROOT/build}"
SYSTOLIC_OPT="$BUILD/bin/systolic-opt"
GEMM_OPT="${GEMM_OPT:-${SYSTOLIC_GEMM_OPT:-$(command -v gemm-opt || true)}}"
if [ -z "$GEMM_OPT" ] || [ ! -x "$GEMM_OPT" ]; then
  echo "BLOCKED: gemm-opt was not found (GEMM_OPT, SYSTOLIC_GEMM_OPT or PATH)" >&2
  exit 1
fi
OUT="${OUT:-$BUILD/test-output/affine_c_gemm/dyn_bounds}"
mkdir -p "$OUT"
cp "$HERE/dyn_bounds.mlir" "$OUT/20-dynamic.mlir"

set -x
"$GEMM_OPT" "$OUT/20-dynamic.mlir" --index-bit-width=64 \
  "--authorize=roots 0 and 1 are separate,roots 0 and 2 are separate,roots 1 and 2 are separate" \
  --max-level=1 --candidates-per-group=1 --timeout-ms=30000 --max-points=1024 \
  "--scope=3:1:2,4:1:2,5:1:2,dim(0.0):1:2,dim(0.1):1:2,dim(1.0):1:2,dim(1.1):1:2,dim(2.0):1:2,dim(2.1):1:2" \
  -o "$OUT/30-nest-records.json"
grep -q '"dynamic_bounds":{"in_bounds":{' "$OUT/30-nest-records.json"
grep -q '"status":"PROVEN","tier":"SYMBOLIC"},"runtime_guard":\[' "$OUT/30-nest-records.json"
# The first layer.
"$GEMM_OPT" --target=systolic "--records=$OUT/30-nest-records.json" --index-bit-width=64 \
  "$OUT/20-dynamic.mlir" -o "$OUT/30-handoff.txt"
grep -q 'nest 0 of dyn_gemm: target systolic: accepted' "$OUT/30-handoff.txt"
grep -q 'extents: M argument 3, N argument 4, K argument 5' "$OUT/30-handoff.txt"
grep -q 'runtime guard: argument 3 >= 1' "$OUT/30-handoff.txt"
grep -q 'runtime guard: extent 0 of root 0 >= argument 3' "$OUT/30-handoff.txt"
! grep -q 'runtime guard: .* in \[' "$OUT/30-handoff.txt"
# The second layer refuses a record whose level 0 names another argument than
# the one the nest's loop runs to, and lowers nothing.
sed 's/"upper_form":{"constant":0,"parameters":\[{"argument":3,/"upper_form":{"constant":0,"parameters":[{"argument":4,/' \
  "$OUT/30-nest-records.json" > "$OUT/35-tampered-records.json"
! cmp -s "$OUT/30-nest-records.json" "$OUT/35-tampered-records.json"
"$SYSTOLIC_OPT" --systolic-declare-fpga-fleet \
  "--systolic-lower-from-records=nest-records=$OUT/35-tampered-records.json report=true" \
  "$OUT/20-dynamic.mlir" -o "$OUT/35-tampered.mlir" 2> "$OUT/35-tampered-report.txt"
grep -q 'GEMM not lowered from its record: nest 0 of dyn_gemm: level 0 of the record runs to argument 4 of the function, and loop 0 of the nest to argument 3 of the function' "$OUT/35-tampered-report.txt"
! grep -q 'systolic.matmul_tile' "$OUT/35-tampered.mlir"
# The second layer, with the first layer's hand-off.
"$SYSTOLIC_OPT" --systolic-declare-fpga-fleet \
  "--systolic-lower-from-records=nest-records=$OUT/30-nest-records.json handoff=$OUT/30-handoff.txt report=true" \
  "$OUT/20-dynamic.mlir" -o "$OUT/40-systolic.mlir" 2> "$OUT/40-report.txt"
grep -q 'GEMM of nest 0 of dyn_gemm with symbolic extents (M argument 3 of the function, verified in \[1, 2\], N argument 4 of the function, verified in \[1, 2\], K argument 5 of the function, verified in \[1, 2\]) lowered from its record as tiles of 4x4x4, 1 exact region(s) each, under a run-time guard of 15 conjunct(s)' "$OUT/40-report.txt"
# No size is bounded from above: the test has no signed "at most".
! grep -q 'arith.cmpi sle' "$OUT/40-systolic.mlir"
grep -q 'systolic.matmul_tile' "$OUT/40-systolic.mlir"
grep -q 'scf.if' "$OUT/40-systolic.mlir"
"$SYSTOLIC_OPT" --lower-systolic-matmul-tile-to-fpga "$OUT/40-systolic.mlir" -o "$OUT/50-fpga.mlir"
"$SYSTOLIC_OPT" --systolic-runtime-to-llvm "$OUT/50-fpga.mlir" \
  -o "$OUT/60-llvm.mlir"
"$LLVM_BUILD/bin/mlir-translate" --mlir-to-llvmir "$OUT/60-llvm.mlir" \
  -o "$OUT/70-kernel.ll"
"$LLVM_BUILD/bin/llc" -O0 -filetype=obj -relocation-model=pic \
  "$OUT/70-kernel.ll" -o "$OUT/70-kernel.o"
"$CLANG" -std=c11 -O0 "$HERE/dyn_bounds_main.c" "$OUT/70-kernel.o" \
  "$ROOT/runtime/offload/soft_runtime.c" -I"$ROOT/runtime/offload" \
  -L"$LLVM_BUILD/lib" -lmlir_c_runner_utils \
  -Wl,-rpath,"$LLVM_BUILD/lib" -o "$OUT/80-dyn-bounds-test"
"$OUT/80-dyn-bounds-test" | tee "$OUT/90-run.txt"
