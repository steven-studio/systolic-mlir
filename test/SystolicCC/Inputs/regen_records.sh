#!/usr/bin/env bash
#
# regen_records.sh [NAME ...] -- the records the driver tests read, made again.
#
# Each test/SystolicCC/NAME.c that offloads through systolic-cc reads records
# made beforehand (--nest-records %S/Inputs/NAME.json), so that a test run
# needs no solver: what runs at test time is gemm-opt's systolic target on
# those records (the hand-off), the lowering, and the program. This script
# makes the records the way the driver itself does when it is given none: it
# compiles NAME.c with systolic-cc, which runs gemm-opt once per translated
# function, and keeps PROGRAM.systolic/10-nest-records.json as Inputs/NAME.json.
#
# A record binds to the text of its nest as the C front end writes it (not to
# line numbers), so the records have to be made again when a function of a
# test, the front end's translation of it, or the option --fp-reassociation
# of its compile changes; a record that no longer binds is refused, and the
# test that expected an offload fails. A record also carries the position of
# its nest in the source (line, location), which nothing reads but which a
# line added above the nest leaves behind: make the records again then too,
# so that the stored file stays what gemm-opt writes. gemm-opt's analysis runs a solver with
# a time limit per query: make the records on a machine that is not loaded
# (the twelve largest programs take four to fifteen minutes each).
#
# Environment: BUILD (this project's build; default <root>/build), GEMM_OPT
# (gemm-opt of gemm-opt-mlir; default: the one the build was configured with,
# SYSTOLIC_GEMM_OPT in its CMakeCache.txt), CLANG (clang 24; default: the
# build's SYSTOLIC_CFRONT_CLANG), LLVM_BUILD (default ~/work/llvm-project/build),
# JOBS (programs at a time; default 4).
#
# With no NAME: every test that reads Inputs/NAME.json, and the two macro
# variants of site_identity.c and reproducibility/gemm_example.c.

set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
BUILD="${BUILD:-$ROOT/build}"
cache() { sed -n "s/^$1:[A-Z]*=//p" "$BUILD/CMakeCache.txt" 2>/dev/null | head -1; }
GEMM_OPT="${GEMM_OPT:-$(cache SYSTOLIC_GEMM_OPT)}"
CLANG="${CLANG:-$(cache SYSTOLIC_CFRONT_CLANG)}"
LLVM_BUILD="${LLVM_BUILD:-$HOME/work/llvm-project/build}"
JOBS="${JOBS:-4}"
for tool in "$BUILD/bin/systolic-cc" "$GEMM_OPT" "$CLANG"; do
  [ -n "$tool" ] && [ -x "$tool" ] || { echo "missing tool: '$tool' (BUILD=$BUILD GEMM_OPT=$GEMM_OPT CLANG=$CLANG)" >&2; exit 2; }
done
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# one NAME: its source, the records it writes, and the options of its compile
one() {
  local name="$1" src out; shift
  case "$name" in
    gemm_example) src="$ROOT/test/reproducibility/gemm_example.c"; out="$ROOT/test/reproducibility/Inputs/gemm_example.json" ;;
    site_identity_macro) src="$HERE/../site_identity.c"; out="$HERE/$name.json"; set -- -DMACRO_COLLISION ;;
    site_identity_single) src="$HERE/../site_identity.c"; out="$HERE/$name.json"; set -- -DMACRO_COLLISION -DSINGLE_MACRO ;;
    *) src="$HERE/../$name.c"; out="$HERE/$name.json" ;;
  esac
  [ -f "$src" ] || { echo "$name: no source $src" >&2; return 1; }
  # The compile may fail after the records are written (site_identity's macro
  # variants are refused on purpose): the records are what is kept.
  "$BUILD/bin/systolic-cc" --runtime=soft --clang "$CLANG" --build-dir "$BUILD" --llvm-build "$LLVM_BUILD" \
      --gemm-opt "$GEMM_OPT" --fp-reassociation --explain "$@" "$src" -o "$WORK/$name" > "$WORK/$name.log" 2>&1
  if [ -s "$WORK/$name.systolic/10-nest-records.json" ]; then
    mkdir -p "$(dirname "$out")"
    cp "$WORK/$name.systolic/10-nest-records.json" "$out"
    echo "$name: $(grep -c '"function"' "$out") function(s), $(grep -c "is offloaded" "$WORK/$name.log") offloaded"
  else
    echo "$name: no records were made: $(tail -1 "$WORK/$name.log")" >&2
    return 1
  fi
}

if [ $# -eq 0 ]; then
  set -- $(cd "$HERE" && ls *.json | sed 's/\.json$//') gemm_example
fi
export -f one cache
export HERE ROOT BUILD GEMM_OPT CLANG LLVM_BUILD WORK
printf '%s\n' "$@" | sort -u | xargs -P "$JOBS" -I{} bash -c 'one "$@"' _ {}
