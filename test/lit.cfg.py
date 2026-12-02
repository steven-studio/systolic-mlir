# -*- Python -*-
import os
import sys

import lit.formats
from lit.llvm import llvm_config

config.name = "SYSTOLIC"
# lit >= 23 removes the external-shell option; the internal shell runs these
# RUN lines (plain pipes) identically everywhere.
config.test_format = lit.formats.ShTest()
config.suffixes = [".mlir", ".c"]

config.test_source_root = os.path.dirname(__file__)
config.test_exec_root = os.path.join(config.systolic_obj_root, "test")

config.substitutions.append(("%PATH%", config.environment["PATH"]))

llvm_config.with_system_environment(["HOME", "INCLUDE", "LIB", "TMP", "TEMP"])

# use_default_substitutions() looks for FileCheck, count and not only in
# llvm_tools_dir, and an LLVM build tree configured without
# LLVM_INSTALL_UTILS / LLVM_BUILD_UTILS (the LLVM 24 build this project uses)
# has FileCheck but no count or not, so lit stopped before running anything.
# The same substitutions, searched in llvm_tools_dir first and then on PATH:
# count and not are version-independent helpers.
from lit.llvm.subst import FindTool, ToolSubst

config.substitutions.append(("%python", '"%s"' % (sys.executable)))
llvm_config.add_tool_substitutions(
    [
        ToolSubst("FileCheck", unresolved="fatal"),
        ToolSubst(r"\| \bcount\b", command=FindTool("count"), verbatim=True,
                  unresolved="fatal"),
        ToolSubst(r"\| \bnot\b", command=FindTool("not"), verbatim=True,
                  unresolved="fatal"),
    ],
    [config.llvm_tools_dir] + config.environment["PATH"].split(os.pathsep),
)
llvm_config.add_err_msg_substitutions()

# Everything here that is not itself a test.
config.excludes = [
    "CMakeLists.txt",
    "lit.cfg.py",
    "lit.site.cfg.py",
    "lit.site.cfg.py.in",
    # test/e2e needs the FPGA (the board or the RTL co-simulation) and is
    # run by test/e2e/run_e2e.sh, not by lit.
    "e2e",
    # Inputs other tests' RUN lines read (%S/Inputs/...); not tests.
    "Inputs",
    # The polynomial analyses have their own standalone CMake and lit projects
    # (research/polynomial-*). Their sources here are test programs and C
    # fixtures such as polynomial-summation/llvm/recurrences.c, not lit tests.
    "polynomial-summation",
    "polynomial-summation-mlir",
    "polynomial-summation-p2a",
    "polynomial-termination",
]


# The C front end (build/bin/systolic-cfront) runs the clang the build names
# (-DSYSTOLIC_CFRONT_CLANG=<clang 24>, see test/CMakeLists.txt). Tests that
# need it say REQUIRES: cfront-clang; without it they are UNSUPPORTED -- no
# other clang on PATH is picked up in its place. Both tools are C programs
# of this build (tools/systolic-cfront, tools/systolic-cc); lit only runs
# them.
if config.cfront_clang:
    config.available_features.add("cfront-clang")
    cfront = os.path.join(config.systolic_tools_dir, "systolic-cfront")
    config.substitutions.append(
        ("%cfront", '"%s" --clang "%s"' % (cfront, config.cfront_clang)))
    # A plain C compile with the same clang, for comparing a program's
    # output with what systolic-cc made of it.
    config.substitutions.append(("%host-cc", '"%s"' % config.cfront_clang))
    # The driver: the front end, gemm-opt's records and hand-off, the lowering
    # from them, the host compile and the link, with the software runtime model
    # (the driver's own default is the board) unless a test says otherwise. The
    # LLVM build is the one llvm_tools_dir belongs to (llc, mlir-translate,
    # mlir_c_runner_utils).
    cc = os.path.join(config.systolic_tools_dir, "systolic-cc")
    config.substitutions.append(
        ("%systolic-cc", '"%s" --runtime=soft --clang "%s" --build-dir "%s" '
         '--llvm-build "%s"' % (cc, config.cfront_clang,
                                config.systolic_obj_root,
                                os.path.dirname(os.path.realpath(
                                    config.llvm_tools_dir)))))

# gemm-opt, the recognizer of gemm-opt-mlir, which the driver runs for the
# records of a program's loop nests and for their hand-off: the one the build
# names (-DSYSTOLIC_GEMM_OPT=<gemm-opt>, see tools/systolic-cc/CMakeLists.txt).
# It is no part of this project. A test whose program has a function to hand
# off says REQUIRES: gemm-opt; without it such a test is UNSUPPORTED -- no
# gemm-opt on PATH is picked up in its place, and nothing stands in for it.
# The tests read records made beforehand (--nest-records %S/Inputs/NAME.json,
# written by gemm-opt: test/SystolicCC/Inputs/README.md), so what runs at test
# time is its systolic target on those records, which takes no solver.
if config.gemm_opt and os.access(config.gemm_opt, os.X_OK):
    config.available_features.add("gemm-opt")
    config.substitutions.append(("%gemm-opt", '"%s"' % config.gemm_opt))

tool_dirs = [config.systolic_tools_dir, config.llvm_tools_dir]
tools = ["systolic-opt", "systolic-translate", "systolic-cost",
         "exact-solver-test", "exact-rational-test", "exact-integer-test"]
llvm_config.add_tool_substitutions(tools, tool_dirs)
