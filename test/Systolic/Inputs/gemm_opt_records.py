#!/usr/bin/env python3
"""The records gemm-opt writes of a lit test's module(s): how the Inputs/NAME.json of the
tests that lower a hand-written loop nest from gemm-opt's records were made, and how to make
them again.

  gemm_opt_records.py TEST.mlir OUT.json [--gemm-opt PATH] [--candidates N]

These tests read them (each says so at its top):

  affine_to_fpga_pipeline.mlir          affine_to_fpga_pipeline_async.mlir
  affine_to_fpga_async_views.mlir       affine_to_fpga_async_views_large.mlir
  affine_to_systolic_depth.mlir         affine_to_systolic_fleet.mlir
  affine_to_systolic_nofleet.mlir       declare_fpga_fleet_pipelined.mlir

A file that lit splits (-split-input-file, on lines `// -----`) is split the same way and
gemm-opt is run on each piece; the function objects are put in one array, since a function's
record binds to its own text, whatever module it is in. Each piece is given to gemm-opt under
the test's own path relative to the repository (test/Systolic/NAME.mlir), in a scratch
directory, with the lines of the other pieces left empty: the position a record gives of a
nest is then the nest's line in the test file, and the records are the same bytes whenever
they are made again of the same file. Every pair of the first six roots
is authorized, at a 64-bit index, with the limits systolic-cc gives gemm-opt
(--max-level=1 --candidates-per-group=4 --timeout-ms=30000). The output is the interchange
form as gemm-opt writes it: one function object a line, keys sorted, no spaces.

Two older tests of the lowering read records made the same way, and this script makes them
again too: lower_from_records_levels.mlir, and lower_from_records_batched.mlir with
--candidates 1 (its records are of one candidate a group).

gemm-opt (of gemm-opt-mlir) is --gemm-opt, else the environment's GEMM_OPT or
SYSTOLIC_GEMM_OPT, else gemm-opt on PATH. Its analysis runs a solver with a time limit per
query: make the records on a machine that is not loaded. The nest_records*.json of this
directory are another matter: records of the tests of that name, written by the research
tool this project's own research build has (research/generalized-gemm/test/fuzz/
nest_gate_records.py).
"""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


def main():
    args = sys.argv[1:]
    tool = os.environ.get("GEMM_OPT") or os.environ.get("SYSTOLIC_GEMM_OPT") or shutil.which("gemm-opt")
    if "--gemm-opt" in args:
        at = args.index("--gemm-opt")
        tool = args[at + 1]
        del args[at:at + 2]
    candidates = "4"
    if "--candidates" in args:
        at = args.index("--candidates")
        candidates = args[at + 1]
        del args[at:at + 2]
    if len(args) != 2 or not tool:
        sys.exit(__doc__)
    source, out = args
    tool = os.path.abspath(tool)
    # The name the records give the file: its path from the repository's root, where it has one.
    root = Path(__file__).resolve().parents[3]
    try:
        name = Path(source).resolve().relative_to(root)
    except ValueError:
        name = Path(Path(source).name)
    lines = Path(source).read_text().split("\n")
    # The pieces lit splits the file into, each as the whole file with the other pieces' lines
    # empty: a nest keeps the line it has in the test.
    pieces, piece = [], []
    for number, line in enumerate(lines):
        if re.match(r"// -----", line):
            pieces.append(piece)
            piece = []
        else:
            piece.append(number)
    pieces.append(piece)
    authorize = "--authorize=" + ",".join(f"roots {x} and {y} are separate" for x in range(6) for y in range(x + 1, 6))
    functions, status = [], 0
    for number, kept in enumerate(pieces):
        kept = set(kept)
        piece = "\n".join(line if at in kept else "" for at, line in enumerate(lines))
        if "func.func" not in piece:
            continue
        with tempfile.TemporaryDirectory() as scratch:
            (Path(scratch) / name).parent.mkdir(parents=True, exist_ok=True)
            (Path(scratch) / name).write_text(piece)
            done = subprocess.run([tool, str(name), "--index-bit-width=64", authorize, "--max-level=1",
                                   f"--candidates-per-group={candidates}", "--timeout-ms=30000"], cwd=scratch,
                                  capture_output=True, text=True)
        if done.returncode != 0:
            print(f"{source}, piece {number}: gemm-opt exit {done.returncode}: {done.stderr.strip()[:300]}", file=sys.stderr)
            status = 1
            continue
        for function in json.loads(done.stdout):
            functions.append(function)
            for nest in function["nests"]:
                print(f"{function['function']} nest {nest.get('nest')}: {nest['status']} {(nest.get('refusals') or [''])[0][:110]}")
    with open(out, "w") as handle:
        handle.write("[\n" + ",\n".join(json.dumps(f, sort_keys=True, separators=(",", ":")) for f in functions) + "\n]\n")
    return status


if __name__ == "__main__":
    sys.exit(main())
