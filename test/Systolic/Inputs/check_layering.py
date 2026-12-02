#!/usr/bin/env python3
"""Architecture rules as a check: what this project may not hold, and what a file may not
depend on.

systolic-mlir is a backend. Which loop nest is a GEMM is said and proved outside it, by
gemm-opt of gemm-opt-mlir; here a nest is lowered from the record gemm-opt writes of it
(--systolic-lower-from-records). The recognizer of affine GEMM nests this project had, the
"legacy frontend" (a library of its own, MLIRSystolicLegacyFrontend, with the pass built on
it and its two test passes), was removed. These rules keep it removed, and keep the lines
that were drawn while it was being set apart.

Three sets of rules (--rules; `all`, the default, is the three of them):

  project     Nothing of the legacy frontend, anywhere. No file of the tree has the name of
              one of its sources or headers. No source, header, build file, script or test
              names one of its headers, its library, its passes or the functions that
              registered them, or its recognizer's types. Looked for as text: a name in a
              comment is refused as well, since what a comment points at is not there.
  backend     The files that lower a GEMM from its record: none of them reaches a header of
              the legacy frontend, through an #include of its own or of a header it
              includes, or in the list of headers the compiler opened for its object. And
              the file that holds the lowering itself names no affine, arith or memref
              operation: how a step is emitted is behind Systolic/MatmulTileLowering.h.
  no-python   The compile pipeline runs no Python. The programs it is made of (the driver
              systolic-cc, the C front end, the passes' library and tool, the runtimes) hold
              no Python file, and none of their sources names Python or a .py file outside a
              comment. Python is for tests and for evaluation scripts, never for a step of a
              compile.

Two ways of looking at a file's dependencies, both used by `backend`:

  the includes   the file's own #include lines, and those of every header of this project
                 that it includes, followed to the end. Needs the sources and nothing else,
                 and says through which line of which file a header comes.
  the compiler   the dependency list the build recorded for the file's object
                 (`ninja -t deps`): every header the compiler really opened, those that come
                 through LLVM's and MLIR's own headers among them.

Exit status: 0 every rule holds; 1 a rule is broken; 2 a check could not be made (a file a
rule names is not there, or the compiler's list was asked for and cannot be read).

Usage:
  check_layering.py --source-root ROOT                     the sources only
                    [--rules all|project|backend|no-python] which rules (default: all)
                    [--build-root DIR]                     and the compiler's list of that build
                    [--find-build-root-from PATH]          ... of the build PATH is inside
                    [--deps-file FILE]                     ... read from FILE (ninja -t deps OBJECT)
                    [--require-deps]                       exit 2 when that list cannot be read
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys

# ---------------------------------------------------------------------------- what was removed

# The sources of the legacy frontend, as lib/Systolic/Transforms had them.
LEGACY_SOURCES = [
    "AffineMatmulToSystolic.cpp", "GeneralizedMatmulToSystolic.cpp", "AffineMatmulAnalysis.cpp",
    "NestRecordGate.cpp", "AffineMatmulPartitioning.cpp", "GeneralAffineMatmul.cpp",
    "KernelCosetLowering.cpp", "RankPartitionExactInclusion.cpp", "RankPartitionRecognizedMacAdapter.cpp",
    "RankPartitionDeviceJobLowering.cpp", "TestAffineMatmulDiscovery.cpp", "IntegerLattice.cpp",
    "TestIntegerLattice.cpp", "LegacyFrontendPasses.cpp",
]

# Its headers, as include/Systolic had them: header (as it was included) -> what it held.
# Every Systolic/RankPartition*.h was one of them; a header of that name is refused whatever
# follows the prefix.
LEGACY_HEADERS = {
    "Systolic/AffineMatmulAnalysis.h": "the recognizer of affine GEMM nests (LogicalMatmul)",
    "Systolic/AffineMatmulPartitioning.h": "the partition of a recognized GEMM's domain, which included the recognizer",
    "Systolic/GeneralAffineMatmul.h": "the general affine path of the recognizer",
    "Systolic/KernelCosetLowering.h": "the kernel-coset path of the recognizer",
    "Systolic/IntegerLattice.h": "the recognizer's lattice",
    "Systolic/GeneralizedMatmulToSystolic.h": "the records mode that asked the recognizer first",
    "Systolic/NestRecordGate.h": "the gate that compared a record with what the recognizer found",
    "Systolic/TensorLogicalSpaces.h": "the tensor spaces of the general affine path",
}
RANK_PARTITION = re.compile(r"(?:^|/)RankPartition\w*\.h$")
RANK_PARTITION_WHAT = "a path built on the recognizer (rank partition)"

# Names no file of the project may hold: (what it is, the pattern).
LEGACY_NAMES = [
    ("the library of the legacy frontend", r"\bMLIRSystolicLegacyFrontend\b"),
    ("the registration of the legacy frontend's passes", r"\bregisterSystolicLegacyFrontendPasses\b"),
    ("the pass of the legacy frontend", r"affine-matmul-to-systolic"),
    ("a test pass of the legacy frontend", r"test-affine-matmul-discovery"),
    ("a test pass of the legacy frontend", r"test-integer-lattice"),
    ("the pass of the legacy frontend", r"\b(?:create|register)AffineMatmulToSystolicPass\b"),
    ("a test pass of the legacy frontend", r"\bregisterTest(?:AffineMatmulDiscovery|IntegerLattice)Pass\b"),
    ("a header of the legacy frontend",
     r"\b(?:AffineMatmulAnalysis|AffineMatmulPartitioning|GeneralAffineMatmul|KernelCosetLowering|IntegerLattice|"
     r"GeneralizedMatmulToSystolic|NestRecordGate|TensorLogicalSpaces|RankPartition\w*)\.h\b"),
    ("the recognizer of affine GEMM nests",
     r"\b(?:LogicalMatmul|recognizeLogicalMatmul|collectAffineMatmulCandidates|AffineMatmulCandidate|"
     r"getDenseLogicalGemm)\b"),
    ("a path built on the recognizer (rank partition)", r"\bRankPartition[A-Z]\w*"),
    # A removed source by its name, with or without .cpp, and whatever is named after it: a
    # comment that says where something came from names it as well as a build file would.
    ("a source of the legacy frontend",
     r"\w*(?:" + "|".join(sorted({re.escape(name[:-len(".cpp")]) for name in LEGACY_SOURCES
                                  if not name.startswith("RankPartition")})) + r")\w*"),
]

# Where the project's own text is: every file under these that is a source, a header, a
# build file, a script, a lit test or a lit configuration.
PROJECT_DIRS = ["lib", "include", "tools", "runtime", "research", "scripts", "eval", "test"]
PROJECT_FILES = ["CMakeLists.txt", "configure.sh"]
SCANNED = re.compile(r"(?:\.(?:c|cc|cpp|h|hpp|td|inc|cmake|py|sh|mlir|test|cfg|in)|(?:^|/)CMakeLists\.txt)$")
# Never looked into: what a build or an editor leaves, and recorded results.
SKIPPED_DIRS = {".git", "__pycache__", "build", "CMakeFiles", "obj_dir"}
# The files that name what is removed in order to keep it removed: this check and the small
# trees it is tested on, and the tests that show the names are refused.
ALLOWED = [
    "test/Systolic/Inputs/check_layering.py",
    "test/Systolic/Inputs/layering/",
    "test/Systolic/architecture_layering.mlir",
    "test/Systolic/backend_layering.mlir",
    "test/Systolic/backend_passes.mlir",
    "test/SystolicCC/driver_options.c",
]

PROJECT_ADVICE = [
    "This project holds no recognizer: which nest is a GEMM is gemm-opt's to say (gemm-opt-mlir), and a nest",
    "is lowered from the record it writes (--systolic-lower-from-records, Systolic/RecordDrivenLowering.h).",
    "Nothing of the removed legacy frontend may come back, not even as a name in a comment or a test.",
    "本專案不含任何辨識器：舊前端（MLIRSystolicLegacyFrontend）已刪除，其檔案、標頭、pass 與符號一律不得再出現；",
    "GEMM 的辨識與驗證由 gemm-opt 負責，後端只從 record 降階。",
]

BACKEND_ADVICE = [
    "A file of the backend must not depend on the legacy frontend, itself or through a header it",
    "includes. What a lowering from records needs of a record is in Systolic/NestRecordChecks.h and",
    "Systolic/NestRecordLowering.h; a box of the logical GEMM space is Systolic/LogicalBox.h. The file",
    "that holds the lowering names no affine, arith or memref operation: put the detail behind",
    "MatmulTileLowering (include/Systolic/MatmulTileLowering.h).",
    "後端檔案不應依賴舊前端（affine 辨識器及其路徑）的標頭；請改用 NestRecordChecks / NestRecordLowering / LogicalBox，",
    "底層 IR 細節請封裝進 `MatmulTileLowering`。",
]

PYTHON_ADVICE = [
    "No step of a compile is Python. The driver (tools/systolic-cc) is a C program that runs the C front end,",
    "gemm-opt, systolic-opt, mlir-translate, llc and clang; a script belongs to the tests or to an evaluation.",
    "編譯管線零 Python 依賴：driver、前端、pass 與 runtime 不得呼叫或內嵌 Python；Python 只用於測試與評估腳本。",
]


def backend_rules():
    low_level = {
        "mlir/Dialect/MemRef/IR/MemRef.h":
            "memref operations: views, tables and matrices are made by MatmulTileLowering",
        "mlir/Dialect/Arith/IR/Arith.h":
            "arith operations: index arithmetic belongs to the emission, not to the walk",
        "mlir/Dialect/Affine/IR/AffineOps.h":
            "affine operations: the lowering from a record names none, and reads the nest through "
            "Systolic/NestRecordLowering.h",
    }
    files = [
        ("RecordDrivenLowering.cpp", "the lowering of a GEMM from its record", low_level),
        ("LowerFromRecords.cpp", "the pass --systolic-lower-from-records", {}),
        ("FrontendHandoff.cpp", "the front end's hand-off, as the lowering reads it", {}),
        ("NestRecordChecks.cpp", "the checks of a record by itself", {}),
        ("NestRecordLowering.cpp", "the record against the nest's own IR", {}),
        ("MatmulTileLowering.cpp", "the steps every lowering shares", {}),
        ("SystolicTilePlan.cpp", "the plan of a GEMM on the fleet", {}),
    ]
    return [{"file": "lib/Systolic/Transforms/" + name, "role": role, "FORBIDDEN": {**LEGACY_HEADERS, **more}}
            for name, role, more in files]


# The programs a compile is made of, and what holds their sources: (directory, with what is
# under its subdirectories). The FPGA runtime's library is the files of runtime/ itself, and
# what a program is linked with is runtime/offload; the other directories of runtime/ are
# harnesses and diagnostics, which no compile runs.
PIPELINE_DIRS = [("tools/systolic-cc", True), ("tools/systolic-cfront", True), ("tools/systolic-opt", True),
                 ("lib", True), ("include", True), ("runtime", False), ("runtime/offload", True)]
PIPELINE_SOURCES = re.compile(r"\.(?:c|cc|cpp|h|hpp|td|inc)$")
PYTHON_NAME = re.compile(r"python|\.py\b", re.I)

INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*[<"]([^>"]+)[>"]', re.M)


def includes_of(path):
    """(header, line number) for every #include of a file."""
    text = path.read_text(errors="replace")
    return [(m.group(1), text.count("\n", 0, m.start()) + 1) for m in INCLUDE.finditer(text)]


def resolve(root, name, including):
    """The project's file that `name` is when `including` includes it, or None (a header of
    LLVM, MLIR, the system, or one the build generates)."""
    for candidate in (including.parent / name, root / "include" / name, root / name):
        if candidate.is_file():
            return candidate
    return None


def forbidden_as(name, forbidden):
    """The forbidden header `name` is, as its rule names it, or None."""
    for header in forbidden:
        if name == header or name.endswith("/" + header):
            return header
    return "Systolic/RankPartition*.h" if RANK_PARTITION.search(name) else None


def scan(root, start, forbidden):
    """Follows the includes from `start` through the project's headers, breadth first. For
    each forbidden header that is met: the shortest chain to it, as (file, line, header) hops."""
    found, seen, frontier = {}, {start}, [(start, [])]
    while frontier:
        following = []
        for path, chain in frontier:
            for name, line in includes_of(path):
                hop = chain + [(path, line, name)]
                header = forbidden_as(name, forbidden)
                if header is not None and header not in found:
                    found[header] = hop
                target = resolve(root, name, path)
                if target is not None and target not in seen:
                    seen.add(target)
                    following.append((target, hop))
        frontier = following
    return found


def compiler_list(root, relative, build, deps_file):
    """The files the compiler opened for the object of `relative`, and why not when it cannot
    be had: (list or None, reason). A record of a build is of an earlier text when one of the
    files it lists is newer than the object, which is when ninja itself would build again."""
    object_name = Path(relative).name + ".o"
    if deps_file is not None:
        try:
            text = Path(deps_file).read_text()
        except OSError as error:
            return None, f"{deps_file}: {error.strerror}"
        source = f"{deps_file}"
    else:
        if build is None:
            return None, "no build directory was given"
        if not (build / "build.ninja").is_file():
            return None, f"{build} is not a Ninja build (no build.ninja)"
        try:
            done = subprocess.run(["ninja", "-C", str(build), "-t", "deps"], capture_output=True, text=True, timeout=600)
        except (OSError, subprocess.TimeoutExpired) as error:
            return None, f"ninja -t deps could not be run: {error}"
        if done.returncode != 0:
            return None, "ninja -t deps failed: " + done.stderr.strip()[-200:]
        text, source = done.stdout, f"ninja -C {build} -t deps"
    # An entry: `OBJECT: #deps N, deps mtime T (VALID)`, then one indented path a line.
    entries, current = {}, None
    for line in text.splitlines():
        if line and not line[0].isspace():
            head = line.split(": #deps", 1)
            current = head[0] if len(head) == 2 else None
            if current is not None:
                entries[current] = {"valid": "(STALE)" not in line, "deps": []}
        elif current is not None and line.strip():
            entries[current]["deps"].append(line.strip())
    mine = [name for name in entries if name.endswith("/" + object_name) or name == object_name]
    if not mine:
        return None, f"{source} has no entry for {object_name}: the file has not been built there"
    deps = []
    for name in mine:
        if not entries[name]["valid"]:
            return None, f"the dependency record of {name} is stale: build again"
        if build is not None and deps_file is None and (build / name).is_file():
            built = (build / name).stat().st_mtime
            listed = [build / d for d in entries[name]["deps"]]  # an absolute path stays what it is
            newer = sorted(said(root, f) for f in listed if f.is_file() and f.stat().st_mtime > built)
            if newer:
                return None, (f"{name} is older than {newer[0]}" + (f" and {len(newer) - 1} more" if len(newer) > 1 else "") +
                              ": its dependency record is of an earlier text; build again")
        deps += entries[name]["deps"]
    return deps, source


def said(root, path):
    try:
        return str(path.relative_to(root))
    except ValueError:
        return str(path)


def project_files(root, dirs, files=(), deep=True):
    """Every regular file under `dirs` of the tree (of each directory itself only, without
    `deep`), and `files` of its top, as paths relative to it, in order. Build and editor
    leftovers are not the project's."""
    out = [name for name in files if (root / name).is_file()]
    for top in dirs:
        for folder, subdirs, names in os.walk(root / top):
            subdirs[:] = sorted(d for d in subdirs if d not in SKIPPED_DIRS and not d.startswith("build")) if deep else []
            for name in sorted(names):
                out.append(str((Path(folder) / name).relative_to(root)))
    return out


def allowed(relative):
    return any(relative == entry or (entry.endswith("/") and relative.startswith(entry)) for entry in ALLOWED)


def check_project(root):
    """The `project` rules: 0 or 1."""
    names = project_files(root, PROJECT_DIRS, PROJECT_FILES)
    broken = 0
    removed = set(LEGACY_SOURCES) | {Path(header).name for header in LEGACY_HEADERS}
    for relative in names:
        if allowed(relative):
            continue
        base = Path(relative).name
        if base in removed or RANK_PARTITION.search(base):
            print(f"ARCHITECTURE VIOLATION: {relative} has the name of a file of the removed legacy frontend")
            broken += 1
    patterns = [(what, re.compile(pattern)) for what, pattern in LEGACY_NAMES]
    looked = 0
    for relative in names:
        if allowed(relative) or not SCANNED.search(relative):
            continue
        looked += 1
        try:
            text = (root / relative).read_text(errors="replace")
        except OSError:
            continue
        for number, line in enumerate(text.splitlines(), 1):
            for what, pattern in patterns:
                match = pattern.search(line)
                if match:
                    print(f"ARCHITECTURE VIOLATION: {relative}:{number} names {match.group(0)} ({what})")
                    broken += 1
                    break
    if broken:
        for line in PROJECT_ADVICE:
            print(line)
        return 1
    print(f"the project: no file of the removed legacy frontend, and none of its names in {looked} file(s) "
          f"of {', '.join(PROJECT_DIRS)}")
    return 0


def check_backend(root, build, deps_file, require_deps):
    """The `backend` rules: 0, 1 or 2."""
    status, advised = 0, False
    for rule in backend_rules():
        relative = rule["file"]
        path = root / relative
        if not path.is_file():
            print(f"CANNOT CHECK: {relative} is not under {root}. If the file was moved or renamed, the rule that guards "
                  f"it must follow it (backend_rules in test/Systolic/Inputs/check_layering.py).")
            status = max(status, 2)
            continue
        forbidden = rule["FORBIDDEN"]
        chains = scan(root, path, forbidden)
        deps, reason = compiler_list(root, relative, build, deps_file)
        unread = deps is None and require_deps
        opened = {}
        for dep in deps or []:
            header = forbidden_as(dep.replace("\\", "/"), forbidden)
            if header is not None:
                opened.setdefault(header, dep)

        def chain_text(header):
            return "; ".join(f"{said(root, file)}:{line} includes {name}" for file, line, name in chains[header])

        broken = [header for header in list(forbidden) + ["Systolic/RankPartition*.h"]
                  if header in chains or header in opened]
        for header in broken:
            print(f"ARCHITECTURE VIOLATION: {relative} ({rule['role']}) depends on {header}")
            if header in chains:
                where = "its own #include" if len(chains[header]) == 1 else "a header it includes"
                print(f"  through {where}: {chain_text(header)}")
                if header in opened:
                    print("  and the compiler's dependency list of its object has it as well")
            else:
                print("  the compiler opened it for this file's object, though no #include of the file or of this "
                      "project's headers names it: it comes through a header of LLVM or MLIR that one of them includes "
                      "(the compiler's -H on the file shows the chain)")
            print(f"  forbidden because it brings {forbidden.get(header, RANK_PARTITION_WHAT)}")
        if broken:
            advised = True
            status = max(status, 1)
        if unread:
            # What the includes show has been said above; the rest is not known, and not passed.
            print(f"CANNOT CHECK: the compiler's dependency list of {relative} cannot be read: {reason}.")
            status = max(status, 2) if not broken else status
        elif not broken:
            looked = "its includes and the compiler's dependency list" if deps is not None else "its includes"
            extra = "" if deps is not None else f" (the compiler's dependency list was not read: {reason})"
            print(f"{relative}: {looked} hold none of the {len(forbidden) + 1} forbidden headers{extra}")
    if advised:
        for line in BACKEND_ADVICE:
            print(line)
    return status


def code_of(text):
    """`text`, a C or C++ source, with every comment blanked out: what is left is what the
    compiler reads, string literals among it. Line numbers are kept."""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            end = text.find("*/", i + 2)
            end = n if end < 0 else end + 2
            out.append("".join("\n" if ch == "\n" else " " for ch in text[i:end]))
            i = end
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def check_no_python(root):
    """The `no-python` rules: 0, 1 or 2."""
    status, looked = 0, 0
    names = []
    for top, deep in PIPELINE_DIRS:
        if not (root / top).is_dir():
            print(f"CANNOT CHECK: {top} is not under {root}. If a program of the pipeline was moved or renamed, "
                  f"PIPELINE_DIRS in test/Systolic/Inputs/check_layering.py must follow it.")
            status = max(status, 2)
            continue
        names += project_files(root, [top], deep=deep)
    broken = 0
    for relative in sorted(set(names)):
        if relative.endswith((".py", ".pyc")):
            print(f"ARCHITECTURE VIOLATION: {relative} is a Python file among the sources of the compile pipeline")
            broken += 1
            continue
        if not PIPELINE_SOURCES.search(relative):
            continue
        looked += 1
        try:
            text = code_of((root / relative).read_text(errors="replace"))
        except OSError:
            continue
        for number, line in enumerate(text.splitlines(), 1):
            match = PYTHON_NAME.search(line)
            if match:
                print(f"ARCHITECTURE VIOLATION: {relative}:{number} names {match.group(0)} outside a comment: "
                      f"{line.strip()[:120]}")
                broken += 1
    if broken:
        for line in PYTHON_ADVICE:
            print(line)
        return max(status, 1)
    if status == 0:
        print(f"the pipeline: no Python file and no name of Python or of a .py file outside a comment in "
              f"{looked} source(s) of {', '.join(top for top, _ in PIPELINE_DIRS)}")
    return status


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--source-root", required=True)
    parser.add_argument("--build-root")
    parser.add_argument("--find-build-root-from")
    parser.add_argument("--deps-file")
    parser.add_argument("--require-deps", action="store_true")
    parser.add_argument("--rules", choices=["all", "project", "backend", "no-python"], default="all")
    args = parser.parse_args()
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    root = Path(args.source_root).resolve()
    build = Path(args.build_root).resolve() if args.build_root else None
    if build is None and args.find_build_root_from:
        for parent in Path(args.find_build_root_from).resolve().parents:
            if (parent / "CMakeCache.txt").is_file():
                build = parent
                break

    status = 0
    if args.rules in ("all", "project"):
        status = max(status, check_project(root))
    if args.rules in ("all", "backend"):
        status = max(status, check_backend(root, build, args.deps_file, args.require_deps))
    if args.rules in ("all", "no-python"):
        status = max(status, check_no_python(root))
    return status


if __name__ == "__main__":
    sys.exit(main())
