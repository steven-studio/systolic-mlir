#!/usr/bin/env bash
#
# run_dyn_bounds_orcjit.sh -- EXPERIMENTAL (branch feat/dynamic-orcjit-hetero): the GEMM of
# dyn_bounds.mlir, whose extents are values of the run, lowered with
# dynamic-strategy=orcjit-hetero (include/Systolic/DynamicGemmJit.h) and run against the same
# loops in C (dyn_bounds_orcjit_main.c), next to the same kernel lowered with the default
# strategy (tiles of 4 x 4 x 4, as run_dyn_bounds.sh), for the comparison.
#
# The records and the hand-off are run_dyn_bounds.sh's (gemm-opt). Then:
#   - the default strategy's output is the same, byte for byte, with and without
#     dynamic-strategy=tiles: the option leaves it alone;
#   - with orcjit-hetero, the second layer lowers the nest to one call of the runtime under
#     the same run-time test (the same 15 conjuncts), with the template embedded, and leaves
#     no tile and no upper bound on a size;
#   - the template, specialized as the runtime does it (--systolic-specialize-dynamic-gemm),
#     at 64x64x64 and at 257x129x65: the static lowering's plan puts tiles on the 8x8 and on
#     the 4x4s;
#   - both programs are compiled (llc -O0) and linked with the software model; the orcjit one
#     with libsystolic_orcjit (-rdynamic: the compiled code finds the model's fpga_* by name);
#   - both run: every element of C against the C loops, bit for bit; per call, the cache hit
#     or miss, the compile and run times, the plan's tiles per device against the
#     invocations the model counted.
#
# The runtime is the software model (runtime/offload/soft_runtime.c), NOT the FPGA: no board
# is touched. Artifacts: build/test-output/affine_c_gemm/dyn_bounds_orcjit (OUT= overrides).
# Exit 0 on PASS. Environment as for run_dyn_bounds.sh (BUILD, GEMM_OPT, LLVM_BUILD, CLANG).

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
LLVM_BUILD="${LLVM_BUILD:-$HOME/work/llvm-project/build}"
CLANG="${CLANG:-$(command -v clang-18 || command -v clang)}"
BUILD="${BUILD:-$ROOT/build}"
SYSTOLIC_OPT="$BUILD/bin/systolic-opt"
ORCJIT_LIB_DIR="$BUILD/lib"
GEMM_OPT="${GEMM_OPT:-${SYSTOLIC_GEMM_OPT:-$(command -v gemm-opt || true)}}"
if [ -z "$GEMM_OPT" ] || [ ! -x "$GEMM_OPT" ]; then
  echo "BLOCKED: gemm-opt was not found (GEMM_OPT, SYSTOLIC_GEMM_OPT or PATH)" >&2
  exit 1
fi
if [ ! -f "$ORCJIT_LIB_DIR/libsystolic_orcjit.so" ]; then
  echo "BLOCKED: $ORCJIT_LIB_DIR/libsystolic_orcjit.so was not built (target systolic_orcjit)" >&2
  exit 1
fi
OUT="${OUT:-$BUILD/test-output/affine_c_gemm/dyn_bounds_orcjit}"
mkdir -p "$OUT/jit"
rm -f "$OUT"/jit/*.specialized.mlir
cp "$HERE/dyn_bounds.mlir" "$OUT/20-dynamic.mlir"

set -x
# The records and the first layer, as run_dyn_bounds.sh.
"$GEMM_OPT" "$OUT/20-dynamic.mlir" --index-bit-width=64 \
  "--authorize=roots 0 and 1 are separate,roots 0 and 2 are separate,roots 1 and 2 are separate" \
  --max-level=1 --candidates-per-group=1 --timeout-ms=30000 --max-points=1024 \
  "--scope=3:1:2,4:1:2,5:1:2,dim(0.0):1:2,dim(0.1):1:2,dim(1.0):1:2,dim(1.1):1:2,dim(2.0):1:2,dim(2.1):1:2" \
  -o "$OUT/30-nest-records.json"
grep -q '"dynamic_bounds":{"in_bounds":{' "$OUT/30-nest-records.json"
"$GEMM_OPT" --target=systolic "--records=$OUT/30-nest-records.json" --index-bit-width=64 \
  "$OUT/20-dynamic.mlir" -o "$OUT/30-handoff.txt"
grep -q 'nest 0 of dyn_gemm: target systolic: accepted' "$OUT/30-handoff.txt"
RECORDS="nest-records=$OUT/30-nest-records.json handoff=$OUT/30-handoff.txt report=true"

# The default strategy, with the option and without it: the same output, byte for byte.
"$SYSTOLIC_OPT" --systolic-declare-fpga-fleet "--systolic-lower-from-records=$RECORDS" \
  "$OUT/20-dynamic.mlir" -o "$OUT/40-tiles.mlir" 2> "$OUT/40-tiles-report.txt"
"$SYSTOLIC_OPT" --systolic-declare-fpga-fleet "--systolic-lower-from-records=$RECORDS dynamic-strategy=tiles" \
  "$OUT/20-dynamic.mlir" -o "$OUT/40-tiles-explicit.mlir" 2> "$OUT/40-tiles-explicit-report.txt"
cmp "$OUT/40-tiles.mlir" "$OUT/40-tiles-explicit.mlir"
grep -q 'lowered from its record as tiles of 4x4x4, 1 exact region(s) each, under a run-time guard of 15 conjunct(s)' "$OUT/40-tiles-report.txt"

# orcjit-hetero: one call of the runtime under the same test; no tile, no upper bound.
"$SYSTOLIC_OPT" --systolic-declare-fpga-fleet \
  "--systolic-lower-from-records=$RECORDS dynamic-strategy=orcjit-hetero jit-template-out=$OUT/41-template.mlir" \
  "$OUT/20-dynamic.mlir" -o "$OUT/41-orcjit.mlir" 2> "$OUT/41-orcjit-report.txt"
grep -q 'lowered from its record for specialization at run time (dynamic-strategy=orcjit-hetero): one call of systolic_orcjit_hetero_gemm under a run-time guard of 15 conjunct(s)' "$OUT/41-orcjit-report.txt"
grep -q 'func.call @systolic_orcjit_hetero_gemm' "$OUT/41-orcjit.mlir"
grep -q 'memref.global "private" constant @__systolic_jit_template_0' "$OUT/41-orcjit.mlir"
! grep -q 'systolic.matmul_tile' "$OUT/41-orcjit.mlir"
! grep -q 'systolic.device' "$OUT/41-orcjit.mlir"
! grep -q 'arith.cmpi sle' "$OUT/41-orcjit.mlir"
grep -q 'systolic.jit.gemm = array<i64: 0, 1, 2>' "$OUT/41-template.mlir"

# The template, specialized as the runtime does it: the 8x8 and the 4x4s both get tiles.
for shape in 64x64x64 257x129x65; do
  IFS=x read -r m n k <<< "$shape"
  "$SYSTOLIC_OPT" "$OUT/41-template.mlir" \
    "--systolic-specialize-dynamic-gemm=m=$m n=$n k=$k report=true" \
    -o "$OUT/42-specialized-$shape.mlir" 2> "$OUT/42-specialized-$shape-report.txt"
  grep -q "GEMM $shape specialized as" "$OUT/42-specialized-$shape-report.txt"
  grep -q 'on @acc_8x8_0' "$OUT/42-specialized-$shape.mlir"
  grep -q 'on @acc_4x4_' "$OUT/42-specialized-$shape.mlir"
  ! grep -q 'scf.for' "$OUT/42-specialized-$shape.mlir"
done

# Both programs, to objects, then linked with the software model.
for strategy in tiles orcjit; do
  input="$OUT/40-tiles.mlir"
  [ "$strategy" = orcjit ] && input="$OUT/41-orcjit.mlir"
  "$SYSTOLIC_OPT" --lower-systolic-matmul-tile-to-fpga "$input" -o "$OUT/50-$strategy-fpga.mlir"
  "$SYSTOLIC_OPT" --systolic-runtime-to-llvm "$OUT/50-$strategy-fpga.mlir" -o "$OUT/60-$strategy-llvm.mlir"
  "$LLVM_BUILD/bin/mlir-translate" --mlir-to-llvmir "$OUT/60-$strategy-llvm.mlir" -o "$OUT/70-$strategy.ll"
  "$LLVM_BUILD/bin/llc" -O0 -filetype=obj -relocation-model=pic "$OUT/70-$strategy.ll" -o "$OUT/70-$strategy.o"
done
grep -q '_mlir_ciface_systolic_orcjit_hetero_gemm' "$OUT/70-orcjit.ll"
"$CLANG" -std=c11 -O0 -DSTRATEGY_TILES "$HERE/dyn_bounds_orcjit_main.c" "$OUT/70-tiles.o" \
  "$ROOT/runtime/offload/soft_runtime.c" -I"$ROOT/runtime/offload" \
  -L"$LLVM_BUILD/lib" -lmlir_c_runner_utils \
  -Wl,-rpath,"$LLVM_BUILD/lib" -o "$OUT/80-tiles-test"
"$CLANG" -std=c11 -O0 "$HERE/dyn_bounds_orcjit_main.c" "$OUT/70-orcjit.o" \
  "$ROOT/runtime/offload/soft_runtime.c" -I"$ROOT/runtime/offload" -I"$ROOT/runtime/orcjit" \
  -L"$ORCJIT_LIB_DIR" -lsystolic_orcjit -L"$LLVM_BUILD/lib" -lmlir_c_runner_utils -rdynamic \
  -Wl,-rpath,"$ORCJIT_LIB_DIR" -Wl,-rpath,"$LLVM_BUILD/lib" -o "$OUT/80-orcjit-test"

# Run: the default strategy, then orcjit-hetero, each on the software model.
"$OUT/80-tiles-test" | tee "$OUT/90-tiles-run.txt"
SYSTOLIC_ORCJIT_VERBOSE=1 SYSTOLIC_ORCJIT_DUMP_DIR="$OUT/jit" "$OUT/80-orcjit-test" \
  2> "$OUT/90-orcjit-runtime.txt" | tee "$OUT/90-orcjit-run.txt"
cat "$OUT/90-orcjit-runtime.txt"
# What the runtime compiled for 64x64x64 and 257x129x65: tiles on the 8x8 and the 4x4s.
for shape in 64x64x64 257x129x65; do
  grep -q 'on @acc_8x8_0' "$OUT/jit/$shape.specialized.mlir"
  grep -q 'on @acc_4x4_' "$OUT/jit/$shape.specialized.mlir"
done
grep -q 'Verification (tiles strategy, software runtime model, not FPGA): PASS' "$OUT/90-tiles-run.txt"
grep -q 'Verification (orcjit-hetero strategy, software runtime model, not FPGA): PASS' "$OUT/90-orcjit-run.txt"
