#!/usr/bin/env bash
#
# run_dyn_bounds_orcjit_board.sh -- EXPERIMENTAL (branch feat/dynamic-orcjit-hetero): the two
# programs of run_dyn_bounds_orcjit.sh -- the GEMM of dyn_bounds.mlir, whose extents are values
# of the run, lowered with dynamic-strategy=orcjit-hetero and with the default strategy
# (tiles) -- linked with the REAL runtime instead of the software model and run on the FPGA:
# runtime/offload/board_stats.c and libsystolic_fpga_runtime.a (fpga_matmul_tiled.cpp,
# dpti_ftdi.cpp: DPTI over the FT2232H with libftdi1), as systolic-cc --runtime board links a
# program; the orcjit-hetero program also with libsystolic_orcjit and -rdynamic, so that the
# code its JIT compiles finds fpga_matmul_tiled_auto_scheduled in the program by name.
#
#   1. run_dyn_bounds_orcjit.sh (REUSE_SOFT=1: its outputs as they are): the objects of both
#      kernels, and both programs on the software model, which must PASS before anything is
#      sent to the board.
#   2. The configuration of the bitstream on the board, SYSTOLIC_FPGA_CONFIG (default: the
#      sealed artifact the board scripts use, scripts/reproducibility/env.board.sh), as the
#      runtime parses it (runtime-dispatch-test --print-config): its K_MAX_8X8 and K_MAX_4X4
#      must be the k_max of the fleet the kernels were compiled for (the runtime's JIT lowers
#      with the same); the .bit it names, when it is here, must have its BITSTREAM_SHA256.
#      The FPGA does not report what it holds (DPTI has no register read): the board is
#      trusted to hold that .bit, programmed beforehand (scripts/reproducibility/run_board.sh
#      program). This script programs nothing.
#   3. Both programs linked with the real runtime.
#   4. On the board, one program at a time, in a clean environment (env -i: no LD_PRELOAD, so
#      no co-simulation stand-in of libftdi, and no inherited SYSTOLIC_* variable), each under
#      three bounds of a hang: the runtime's wait for a result (SYSTOLIC_DPTI_TIMEOUT_MS, 5000;
#      the invocation fails with -8 and the session refuses every later one with -14), the
#      harness's watchdog on each call of the kernel (DYN_GEMM_CALL_TIMEOUT_S, 600), and
#      timeout(1) on the program (RUN_TIMEOUT_S, 3600; DISPATCH_TIMEOUT_S, 120):
#        a. runtime-dispatch-test: the runtime alone, k = 1, K_MAX - 1 and K_MAX on the 8x8
#           and the 4x4s;
#        b. orcjit-hetero, every run: cache misses and hits, times, every element of C;
#        c. tiles, every run: the same, for the comparison;
#        d. (TRACE=1, the default) orcjit-hetero again with SYSTOLIC_RUNTIME_TRACE=1: the
#           invocations by device and job.k as the runtime sent them and got their results
#           back, against the tiles of the plans the runtime compiled (the variable-K
#           descriptors, k < 16, among them); and tiles with the trace on its small runs.
#
# Opens the FT2232H link: run it only when nothing else uses the board. Artifacts:
# build/test-output/affine_c_gemm/dyn_bounds_orcjit_board (OUT= overrides; SOFT_OUT= the
# software model's). Exit 0 on PASS. Environment as for run_dyn_bounds_orcjit.sh (BUILD,
# GEMM_OPT, LLVM_BUILD, CLANG).

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
LLVM_BUILD="${LLVM_BUILD:-$HOME/work/llvm-project/build}"
CLANG="${CLANG:-$(command -v clang-18 || command -v clang)}"
BUILD="${BUILD:-$ROOT/build}"
SOFT_OUT="${SOFT_OUT:-$BUILD/test-output/affine_c_gemm/dyn_bounds_orcjit}"
OUT="${OUT:-$BUILD/test-output/affine_c_gemm/dyn_bounds_orcjit_board}"
SEALED="$ROOT/artifacts/fpga/tile_pipelined/1x8x8-3x4x4/2026-10-25-k8_16-k4_16/fpga_config.txt"
CONFIG="${SYSTOLIC_FPGA_CONFIG:-$SEALED}"
DPTI_TIMEOUT_MS="${SYSTOLIC_DPTI_TIMEOUT_MS:-5000}"
CALL_TIMEOUT_S="${DYN_GEMM_CALL_TIMEOUT_S:-600}"
RUN_TIMEOUT_S="${RUN_TIMEOUT_S:-3600}"
DISPATCH_TIMEOUT_S="${DISPATCH_TIMEOUT_S:-120}"
TRACE="${TRACE:-1}"
RUNTIME_LIB="$BUILD/runtime/libsystolic_fpga_runtime.a"
DISPATCH="$BUILD/bin/runtime-dispatch-test"
TIMEOUT_BIN="$(command -v timeout)"

blocked() { echo "BLOCKED: $*" >&2; exit 1; }
[ -f "$RUNTIME_LIB" ] || blocked "$RUNTIME_LIB was not built (target systolic_fpga_runtime)"
[ -x "$DISPATCH" ] || blocked "$DISPATCH was not built (target runtime-dispatch-test)"
[ -f "$BUILD/lib/libsystolic_orcjit.so" ] || blocked "libsystolic_orcjit.so was not built"
[ -n "$TIMEOUT_BIN" ] || blocked "timeout(1) was not found"
FTDI_LIBS="$(pkg-config --libs libftdi1)" || blocked "pkg-config libftdi1 failed"
mkdir -p "$OUT/jit" "$OUT/jit-trace"
rm -f "$OUT"/jit/*.specialized.mlir "$OUT"/jit-trace/*.specialized.mlir

{
  echo "date: $(date -Iseconds)"
  echo "source: $(git -C "$ROOT" rev-parse HEAD 2>/dev/null || echo unknown)$(git -C "$ROOT" diff --quiet HEAD -- 2>/dev/null || echo ' (with uncommitted changes)')"
  (cd "$ROOT" && sha256sum "test/e2e/affine_c/$(basename "$0")" test/e2e/affine_c/dyn_bounds_orcjit_main.c)
  echo "configuration: $CONFIG"
} | tee "$OUT/00-run.txt"

# 1. The software model first: the objects, and PASS on the model.
if [ "${REUSE_SOFT:-0}" != 1 ]; then
  echo "== software model: run_dyn_bounds_orcjit.sh (log: $OUT/10-soft-model.log)"
  if ! OUT="$SOFT_OUT" bash "$HERE/run_dyn_bounds_orcjit.sh" > "$OUT/10-soft-model.log" 2>&1; then
    tail -n 30 "$OUT/10-soft-model.log"
    echo "BOARD RUN NOT STARTED: the software model failed"
    exit 1
  fi
fi
for f in 40-tiles.mlir 41-template.mlir 70-tiles.o 70-orcjit.o 90-tiles-run.txt 90-orcjit-run.txt; do
  [ -f "$SOFT_OUT/$f" ] || blocked "$SOFT_OUT/$f is missing: run run_dyn_bounds_orcjit.sh"
done
grep -q 'Verification (tiles strategy, software runtime model, not FPGA): PASS' "$SOFT_OUT/90-tiles-run.txt"
grep -q 'Verification (orcjit-hetero strategy, software runtime model, not FPGA): PASS' "$SOFT_OUT/90-orcjit-run.txt"
echo "software model: both strategies PASS ($SOFT_OUT)" | tee -a "$OUT/00-run.txt"

# 2. The configuration, as the runtime reads it, against the fleet the kernels were compiled for.
[ -f "$CONFIG" ] || blocked "no configuration $CONFIG"
PARSED="$(env -i "SYSTOLIC_FPGA_CONFIG=$CONFIG" "$DISPATCH" --print-config)" ||
  blocked "the runtime refuses the configuration $CONFIG"
k8="$(sed -n 's/^K_MAX_8X8=//p' <<< "$PARSED")"
k4="$(sed -n 's/^K_MAX_4X4=//p' <<< "$PARSED")"
for model in "$SOFT_OUT/40-tiles.mlir" "$SOFT_OUT/41-template.mlir"; do
  for dev in acc_8x8_0 acc_4x4_0 acc_4x4_1 acc_4x4_2; do
    want="$k4"
    [ "$dev" = acc_8x8_0 ] && want="$k8"
    got="$(sed -n "s/.*systolic.device @$dev .* k_max = \([0-9]*\) .*/\1/p" "$model")"
    [ "$got" = "$want" ] || blocked "@$dev of $(basename "$model") has k_max = '$got'; the configuration's is $want"
  done
done
bit="$(sed -n 's/^BITSTREAM=//p' "$CONFIG" | tail -n 1)"
want_sha="$(sed -n 's/^BITSTREAM_SHA256=//p' "$CONFIG" | tail -n 1)"
case "$bit" in /*) ;; ?*) bit="$(dirname "$CONFIG")/$bit" ;; esac
if [ -n "$bit" ] && [ -f "$bit" ]; then
  got_sha="$(sha256sum "$bit" | cut -d' ' -f1)"
  [ "$got_sha" = "$want_sha" ] || blocked "$bit has sha256 $got_sha, the configuration says $want_sha"
  bit_note="$bit, sha256 $got_sha = BITSTREAM_SHA256"
else
  bit_note="the configuration's .bit is not here: its sha256 is not checked"
fi
{
  echo "host configuration (runtime parse): $(tr '\n' ' ' <<< "$PARSED")"
  echo "fleet k_max of the kernels: 8x8 $k8, 4x4 $k4 (= the configuration's)"
  echo "bitstream: $bit_note"
  echo "  the FPGA does not report what it holds: the board is trusted to hold this .bit"
} | tee -a "$OUT/00-run.txt"
if command -v lsusb > /dev/null 2>&1; then
  usb="$(lsusb -d 0403:6010 || true)"
  [ -n "$usb" ] || blocked "no FT2232H (0403:6010) on USB"
  echo "USB: $usb" | tee -a "$OUT/00-run.txt"
fi

# 3. Both programs with the real runtime.
set -x
"$CLANG" -std=c11 -O0 -DSTRATEGY_TILES -DBOARD_RUNTIME "$HERE/dyn_bounds_orcjit_main.c" \
  "$SOFT_OUT/70-tiles.o" "$ROOT/runtime/offload/board_stats.c" -I"$ROOT/runtime/offload" \
  -I"$ROOT/runtime" "$RUNTIME_LIB" $FTDI_LIBS -lstdc++ -L"$LLVM_BUILD/lib" -lmlir_c_runner_utils \
  -Wl,-rpath,"$LLVM_BUILD/lib" -lm -o "$OUT/80-tiles-board"
"$CLANG" -std=c11 -O0 -DBOARD_RUNTIME "$HERE/dyn_bounds_orcjit_main.c" "$SOFT_OUT/70-orcjit.o" \
  "$ROOT/runtime/offload/board_stats.c" -I"$ROOT/runtime/offload" -I"$ROOT/runtime" \
  -I"$ROOT/runtime/orcjit" "$RUNTIME_LIB" $FTDI_LIBS -lstdc++ -L"$BUILD/lib" -lsystolic_orcjit \
  -L"$LLVM_BUILD/lib" -lmlir_c_runner_utils -rdynamic -Wl,-rpath,"$BUILD/lib" \
  -Wl,-rpath,"$LLVM_BUILD/lib" -lm -o "$OUT/80-orcjit-board"
set +x
# The compiled code's runtime calls resolve in the program (dlsym): it must export them.
# (grep without -q reads all of nm's output: under pipefail, grep -q's early exit would make
# nm die of SIGPIPE and the check fail although the symbol is there.)
nm -D --defined-only "$OUT/80-orcjit-board" | grep ' T fpga_matmul_tiled_auto_scheduled$' > /dev/null ||
  blocked "80-orcjit-board does not export fpga_matmul_tiled_auto_scheduled"
for p in 80-tiles-board 80-orcjit-board; do
  nm "$OUT/$p" | grep ' T dpti_ftdi_read_exact_session$' > /dev/null ||
    blocked "$p does not have the DPTI runtime (dpti_ftdi.cpp) in it"
  nm -D "$OUT/$p" | grep ' U ftdi_usb_open' > /dev/null || blocked "$p does not link libftdi1"
done

# 4. On the board. board_run LOG SECONDS PROGRAM [VAR=VALUE...] [-- RUN...]
CLEAN_ENV=(env -i "PATH=/usr/bin:/bin" "HOME=$HOME" "SYSTOLIC_FPGA_CONFIG=$CONFIG"
           "SYSTOLIC_DPTI_TIMEOUT_MS=$DPTI_TIMEOUT_MS" "DYN_GEMM_CALL_TIMEOUT_S=$CALL_TIMEOUT_S"
           "SYSTOLIC_RUNTIME_TIMING=1")
VERDICTS=()
board_run() {
  local log="$1" seconds="$2" prog="$3"
  shift 3
  local vars=() rc t0 t1
  while [ $# -gt 0 ] && [ "$1" != -- ]; do
    vars+=("$1")
    shift
  done
  [ $# -gt 0 ] && shift
  echo "== $(date -Iseconds) $(basename "$prog") ${*:-(every run)} ${vars[*]:-} (timeout ${seconds} s)"
  t0="$(date +%s.%N)"
  set +e
  "${CLEAN_ENV[@]}" "${vars[@]}" "$TIMEOUT_BIN" --kill-after=30 "$seconds" "$prog" "$@" \
    2> "${log%.txt}-stderr.txt" | tee "$log"
  rc="${PIPESTATUS[0]}"
  set -e
  t1="$(date +%s.%N)"
  printf '%s: exit %s after %s s%s\n' "$(basename "$log")" "$rc" \
    "$(awk -v a="$t0" -v b="$t1" 'BEGIN { printf "%.1f", b - a }')" \
    "$([ "$rc" = 124 ] || [ "$rc" = 137 ] && echo ' -- TIMEOUT: a hang was cut off')" |
    tee -a "$OUT/00-run.txt"
  return "$rc"
}
verdict() {  # NAME, then the check as a command
  local name="$1"
  shift
  if "$@"; then VERDICTS+=("PASS  $name"); else VERDICTS+=("FAIL  $name"); fi
}

board_run "$OUT/85-dispatch.txt" "$DISPATCH_TIMEOUT_S" "$DISPATCH" || true
verdict "runtime-dispatch-test (k = 1, K_MAX - 1, K_MAX; 8x8 and 4x4)" \
  grep -q '^RUNTIME DISPATCH: PASS$' "$OUT/85-dispatch.txt"
if [ "${VERDICTS[-1]:0:4}" != PASS ]; then
  printf '%s\n' "${VERDICTS[@]}"
  echo "BOARD E2E (dyn_bounds_orcjit): FAIL -- the runtime does not work with the board; nothing else was run"
  exit 1
fi

board_run "$OUT/90-orcjit-board.txt" "$RUN_TIMEOUT_S" "$OUT/80-orcjit-board" \
  SYSTOLIC_ORCJIT_VERBOSE=1 "SYSTOLIC_ORCJIT_DUMP_DIR=$OUT/jit" || true
verdict "orcjit-hetero on the board, every run" \
  grep -q '^Verification (orcjit-hetero strategy, FPGA hardware): PASS$' "$OUT/90-orcjit-board.txt"

board_run "$OUT/91-tiles-board.txt" "$RUN_TIMEOUT_S" "$OUT/80-tiles-board" || true
verdict "tiles on the board, every run" \
  grep -q '^Verification (tiles strategy, FPGA hardware): PASS$' "$OUT/91-tiles-board.txt"

for log in 90-orcjit-board.txt 91-tiles-board.txt; do
  [ ! -f "$OUT/$log" ] ||
    verdict "$log: backend is the board's runtime" \
      grep -q '^runtime backend = FPGA board over DPTI (libsystolic_fpga_runtime)$' "$OUT/$log"
done

# The invocations by (device, job.k) a trace counted, from its stderr.
trace_counts() {
  sed -n 's/^\[fpga-runtime\] job [0-9]* -> device \([0-9]*\) .*, job\.k=\([0-9]*\),.*/\1 \2/p' "$1" |
    awk '{ n[$1 " " $2]++ } END { for (x in n) print x, n[x] }' | sort -n -k1,1 -k2,2
}

if [ "$TRACE" = 1 ]; then
  board_run "$OUT/92-orcjit-trace.txt" "$RUN_TIMEOUT_S" "$OUT/80-orcjit-board" \
    SYSTOLIC_RUNTIME_TRACE=1 "SYSTOLIC_ORCJIT_DUMP_DIR=$OUT/jit-trace" || true
  verdict "orcjit-hetero on the board with the runtime trace, every run" \
    grep -q '^Verification (orcjit-hetero strategy, FPGA hardware): PASS$' "$OUT/92-orcjit-trace.txt"
  # The plan: per shape the runtime compiled, its tiles by (device, k), times the calls of
  # that shape in the run (its lines "M=.. N=.. K=..: cache ...").
  : > "$OUT/93-k-planned.tmp"
  for f in "$OUT"/jit-trace/*.specialized.mlir; do
    [ -f "$f" ] || continue
    IFS=x read -r m n k <<< "$(basename "$f" .specialized.mlir)"
    calls="$(grep -c ": M=$m N=$n K=$k: cache " "$OUT/92-orcjit-trace.txt" || true)"
    { grep -o 'k = [0-9]* on @acc_[0-9x_]*' "$f" || true; } |
      awk -v c="$calls" '{ d = $5 == "@acc_8x8_0" ? 0 : $5 == "@acc_4x4_0" ? 1 :
                               $5 == "@acc_4x4_1" ? 2 : $5 == "@acc_4x4_2" ? 3 : -1
                           n[d " " $3] += c }
                         END { for (x in n) print x, n[x] }' >> "$OUT/93-k-planned.tmp"
  done
  awk '{ n[$1 " " $2] += $3 } END { for (x in n) print x, n[x] }' "$OUT/93-k-planned.tmp" |
    sort -n -k1,1 -k2,2 > "$OUT/93-k-planned.txt"
  rm -f "$OUT/93-k-planned.tmp"
  trace_counts "$OUT/92-orcjit-trace-stderr.txt" > "$OUT/93-k-sent.txt"
  {
    echo "orcjit-hetero invocations by device and job.k (device count): planned / sent and completed"
    join -a 1 -a 2 -e 0 -o 0,1.2,2.2 \
      <(awk '{ print $1 "_" $2, $3 }' "$OUT/93-k-planned.txt" | sort) \
      <(awk '{ print $1 "_" $2, $3 }' "$OUT/93-k-sent.txt" | sort) |
      tr '_' ' ' | sort -n -k1,1 -k2,2 |
      awk '{ printf "  device %s k = %2s: %7s / %7s%s\n", $1, $2, $3, $4, $2 < 16 ? "  (k < 16)" : "" }'
    awk '$2 < 16 { s += $3 } END { printf "  k < 16: %d invocation(s) sent and completed\n", s }' "$OUT/93-k-sent.txt"
  } | tee "$OUT/93-k-orcjit.txt"
  verdict "orcjit-hetero: every (device, k) the plans give was sent, as often" \
    cmp -s "$OUT/93-k-planned.txt" "$OUT/93-k-sent.txt"
  verdict "orcjit-hetero: variable-K descriptors (k < 16) were among them" \
    awk '$2 < 16 { found = 1 } END { exit !found }' "$OUT/93-k-sent.txt"

  # tiles: every tile of its plan is 4 x 4 x 4; the small runs, with the trace.
  board_run "$OUT/94-tiles-trace.txt" "$RUN_TIMEOUT_S" "$OUT/80-tiles-board" \
    SYSTOLIC_RUNTIME_TRACE=1 -- unaligned-7x5x9 unaligned-13x11x6 smaller-than-a-tile-3x2x1 || true
  verdict "tiles on the board with the runtime trace, small runs" \
    grep -q '^Verification (tiles strategy, FPGA hardware): PASS$' "$OUT/94-tiles-trace.txt"
  trace_counts "$OUT/94-tiles-trace-stderr.txt" > "$OUT/95-k-tiles-sent.txt"
  {
    echo "tiles invocations by device and job.k (device k count), small runs:"
    sed 's/^/  /' "$OUT/95-k-tiles-sent.txt"
  } | tee "$OUT/95-k-tiles.txt"
  verdict "tiles: every invocation was job.k = 4 on device 1, as the 4x4x4 tiles say" \
    awk 'NF { if ($1 != 1 || $2 != 4) bad = 1; n += $3 } END { exit bad || n == 0 }' \
    "$OUT/95-k-tiles-sent.txt"
fi

# The runtime's timing line at close (SYSTOLIC_RUNTIME_TIMING): per-invocation latency.
for log in 90-orcjit-board 91-tiles-board; do
  [ ! -f "$OUT/$log-stderr.txt" ] ||
    sed -n "s/^\[fpga-runtime\] timing /$log: /p" "$OUT/$log-stderr.txt" | tee -a "$OUT/00-run.txt"
done

echo
printf '%s\n' "${VERDICTS[@]}" | tee -a "$OUT/00-run.txt"
failed_checks=0
for v in "${VERDICTS[@]}"; do
  [ "${v:0:4}" = PASS ] || failed_checks=$((failed_checks + 1))
done
if [ "$failed_checks" -ne 0 ]; then
  echo "BOARD E2E (dyn_bounds_orcjit): FAIL" | tee -a "$OUT/00-run.txt"
  exit 1
fi
echo "BOARD E2E (dyn_bounds_orcjit): PASS on the FPGA (configuration $CONFIG)" | tee -a "$OUT/00-run.txt"
