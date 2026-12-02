// What this project may not hold, kept by a check (Inputs/check_layering.py, which lists what
// is forbidden and why). systolic-mlir is a backend: which loop nest is a GEMM is said and
// proved by gemm-opt (gemm-opt-mlir), and a nest is lowered from the record it writes. The
// recognizer of affine GEMM nests this project had, the legacy frontend
// (MLIRSystolicLegacyFrontend, the pass --affine-matmul-to-systolic and its two test passes),
// was removed, and stays removed: no file of the tree has the name of one of its sources or
// headers, and no source, header, build file, script or test names its library, its passes,
// its headers or its recognizer. And no step of a compile is Python: the driver, the front
// end, the passes and the runtimes hold no Python file and name none outside a comment.
// backend_layering.mlir has the rules on what the lowering's own files may depend on.
//
// The first two commands check the tree. The others check the checker, on small trees under
// Inputs/layering that each break a rule one way.

// The tree: nothing of the legacy frontend in it, by file name or by name in a file.
// RUN: %python %S/Inputs/check_layering.py --rules project --source-root %S/../.. | FileCheck %s --check-prefix=TREE
// TREE-NOT: ARCHITECTURE VIOLATION
// TREE: the project: no file of the removed legacy frontend, and none of its names in {{[0-9]+}} file(s) of lib, include, tools, runtime, research, scripts, eval, test

// The tree: no Python among the programs a compile is made of.
// RUN: %python %S/Inputs/check_layering.py --rules no-python --source-root %S/../.. | FileCheck %s --check-prefix=PIPELINE
// PIPELINE-NOT: ARCHITECTURE VIOLATION
// PIPELINE: the pipeline: no Python file and no name of Python or of a .py file outside a comment in {{[0-9]+}} source(s) of tools/systolic-cc, tools/systolic-cfront, tools/systolic-opt, lib, include, runtime, runtime/offload

// A tree that keeps every rule. Its driver's comment says that a driver was once written in
// Python, and a harness of its runtime is a Python file no compile runs: neither is refused.
// RUN: %python %S/Inputs/check_layering.py --source-root %S/Inputs/layering/clean | FileCheck %s --check-prefix=CLEAN
// CLEAN-NOT: ARCHITECTURE VIOLATION
// CLEAN: the project: no file of the removed legacy frontend
// CLEAN: lib/Systolic/Transforms/RecordDrivenLowering.cpp: its includes hold none of the
// CLEAN: the pipeline: no Python file and no name of Python

// The legacy frontend comes back, each way a rule names: a source and a header of its names,
// its library in a build file, a removed source named in a comment of the backend, the
// registration of its passes in the tool, its pass as an option the driver gives, a test pass
// in a test's RUN line, its recognizer in a comment.
// RUN: not %python %S/Inputs/check_layering.py --rules project --source-root %S/Inputs/layering/legacy_back | FileCheck %s --check-prefix=BACK
// BACK:      ARCHITECTURE VIOLATION: lib/Systolic/Transforms/AffineMatmulAnalysis.cpp has the name of a file of the removed legacy frontend
// BACK-NEXT: ARCHITECTURE VIOLATION: include/Systolic/RankPartitionKernelCoset.h has the name of a file of the removed legacy frontend
// BACK-NEXT: ARCHITECTURE VIOLATION: lib/Systolic/Transforms/CMakeLists.txt:2 names MLIRSystolicLegacyFrontend (the library of the legacy frontend)
// BACK-NEXT: ARCHITECTURE VIOLATION: lib/Systolic/Transforms/MatmulTileLowering.cpp:2 names AffineMatmulToSystolic (a source of the legacy frontend)
// BACK-NEXT: ARCHITECTURE VIOLATION: tools/systolic-cc/systolic-cc.c:2 names affine-matmul-to-systolic (the pass of the legacy frontend)
// BACK-NEXT: ARCHITECTURE VIOLATION: tools/systolic-opt/systolic-opt.cpp:4 names registerSystolicLegacyFrontendPasses (the registration of the legacy frontend's passes)
// BACK-NEXT: ARCHITECTURE VIOLATION: test/Systolic/lower.mlir:1 names test-affine-matmul-discovery (a test pass of the legacy frontend)
// BACK-NEXT: ARCHITECTURE VIOLATION: test/Systolic/lower.mlir:2 names recognizeLogicalMatmul (the recognizer of affine GEMM nests)
// BACK-NEXT: This project holds no recognizer: which nest is a GEMM is gemm-opt's to say (gemm-opt-mlir), and a nest
// BACK:      本專案不含任何辨識器：舊前端（MLIRSystolicLegacyFrontend）已刪除，其檔案、標頭、pass 與符號一律不得再出現；
// BACK-NOT:  the project: no file of the removed legacy frontend

// A step of the compile is Python: the driver names an interpreter and a script, a Python
// file sits among the driver's sources, and what a program is linked with names Python.
// RUN: not %python %S/Inputs/check_layering.py --rules no-python --source-root %S/Inputs/layering/python_step | FileCheck %s --check-prefix=PYTHON
// PYTHON:      ARCHITECTURE VIOLATION: runtime/offload/soft_runtime.c:2 names Python outside a comment
// PYTHON-NEXT: ARCHITECTURE VIOLATION: tools/systolic-cc/make_records.py is a Python file among the sources of the compile pipeline
// PYTHON-NEXT: ARCHITECTURE VIOLATION: tools/systolic-cc/systolic-cc.c:2 names python outside a comment
// PYTHON:      編譯管線零 Python 依賴
// PYTHON-NOT:  the pipeline: no Python file

// What cannot be checked is not passed: a program of the pipeline is not where the rule says.
// RUN: not %python %S/Inputs/check_layering.py --rules no-python --source-root %S/Inputs/layering/nowhere | FileCheck %s --check-prefix=MOVED
// MOVED: CANNOT CHECK: tools/systolic-cc is not under
// MOVED-NOT: the pipeline: no Python file
