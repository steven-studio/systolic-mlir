#!/usr/bin/env bash
#
# run_tables.sh -- a GEMM whose view of B has no affine closed form
# (tables_ksquared.mlir: C[i][j] += A[i][k] * B[k * k][j], 4 x 4 x 4) through
# the same compiler stages as run_strided.sh, checked bit for bit, element by
# element, against the same loops in C (tables_main.c). The nest is lowered
# from the record gemm-opt writes of it, by tables of the nest's addresses;
# the script fails unless the lowering says so and the output has a tile.
#
# The runtime is the software model (runtime/offload/soft_runtime.c), NOT the
# FPGA. Artifacts: build/test-output/affine_c_gemm/tables_ksquared (OUT=
# overrides). Exit 0 on PASS. Environment as for run_strided.sh (BUILD,
# GEMM_OPT, LLVM_BUILD, CLANG).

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
OUT="${OUT:-$BUILD/test-output/affine_c_gemm/tables_ksquared}"
mkdir -p "$OUT"
cp "$HERE/tables_ksquared.mlir" "$OUT/20-affine.mlir"

set -x
"$GEMM_OPT" "$OUT/20-affine.mlir" --index-bit-width=64 \
  "--authorize=roots 0 and 1 are separate,roots 0 and 2 are separate,roots 1 and 2 are separate" \
  --max-level=1 --candidates-per-group=4 --timeout-ms=30000 -o "$OUT/30-nest-records.json"
"$GEMM_OPT" --target=systolic "--records=$OUT/30-nest-records.json" --index-bit-width=64 \
  "$OUT/20-affine.mlir" -o "$OUT/30-handoff.txt"
grep -q 'operands: tables of the nest.s addresses' "$OUT/30-handoff.txt"
"$SYSTOLIC_OPT" --systolic-declare-fpga-fleet \
  "--systolic-lower-from-records=nest-records=$OUT/30-nest-records.json report=true" \
  "$OUT/20-affine.mlir" -o "$OUT/40-systolic.mlir" 2> "$OUT/40-report.txt"
grep -q 'of nest 0 of k_squared lowered from its record .*(tables: the nest.s own addresses at its 64 iterations' "$OUT/40-report.txt"
grep -q 'systolic.matmul_tile' "$OUT/40-systolic.mlir"
"$SYSTOLIC_OPT" --lower-systolic-matmul-tile-to-fpga "$OUT/40-systolic.mlir" -o "$OUT/50-fpga.mlir"
"$SYSTOLIC_OPT" --systolic-runtime-to-llvm "$OUT/50-fpga.mlir" \
  -o "$OUT/60-llvm.mlir"
"$LLVM_BUILD/bin/mlir-translate" --mlir-to-llvmir "$OUT/60-llvm.mlir" \
  -o "$OUT/70-kernel.ll"
"$LLVM_BUILD/bin/llc" -O0 -filetype=obj -relocation-model=pic \
  "$OUT/70-kernel.ll" -o "$OUT/70-kernel.o"
"$CLANG" -std=c11 -O0 "$HERE/tables_main.c" "$OUT/70-kernel.o" \
  "$ROOT/runtime/offload/soft_runtime.c" -I"$ROOT/runtime/offload" \
  -L"$LLVM_BUILD/lib" -lmlir_c_runner_utils \
  -Wl,-rpath,"$LLVM_BUILD/lib" -o "$OUT/80-tables-test"
"$OUT/80-tables-test" | tee "$OUT/90-run.txt"
