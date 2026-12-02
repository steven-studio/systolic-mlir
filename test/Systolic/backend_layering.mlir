// What the files of the lowering may depend on, by the same check as
// architecture_layering.mlir with its `backend` rules (Inputs/check_layering.py). The files
// that lower a GEMM from its verified record (--systolic-lower-from-records), the front end's
// hand-off as they read it, and the steps every lowering shares reach no header of the
// removed legacy frontend (the recognizer of affine GEMM nests, its partitioner, the paths
// built on it, every RankPartition header, the gate that compared a record with what the
// recognizer found): neither by an #include of their own, nor through a header they include,
// nor in the list of headers the compiler opened for their objects. And the file that holds
// the lowering itself names no affine, arith or memref operation: how a step is emitted is
// behind Systolic/MatmulTileLowering.h.

// The tree and this build. A build whose dependency lists cannot be read is not passed.
// RUN: %python %S/Inputs/check_layering.py --rules backend --source-root %S/../.. --find-build-root-from %t --require-deps | FileCheck %s --check-prefix=TREE
// TREE-NOT: ARCHITECTURE VIOLATION
// TREE: lib/Systolic/Transforms/RecordDrivenLowering.cpp: its includes and the compiler's dependency list hold none of the 12 forbidden headers
// TREE: lib/Systolic/Transforms/LowerFromRecords.cpp: its includes and the compiler's dependency list hold none of the 9 forbidden headers
// TREE: lib/Systolic/Transforms/FrontendHandoff.cpp: its includes and the compiler's dependency list hold none of the 9 forbidden headers
// TREE: lib/Systolic/Transforms/NestRecordChecks.cpp: its includes and the compiler's dependency list hold none of the 9 forbidden headers
// TREE: lib/Systolic/Transforms/NestRecordLowering.cpp: its includes and the compiler's dependency list hold none of the 9 forbidden headers
// TREE: lib/Systolic/Transforms/MatmulTileLowering.cpp: its includes and the compiler's dependency list hold none of the 9 forbidden headers
// TREE: lib/Systolic/Transforms/SystolicTilePlan.cpp: its includes and the compiler's dependency list hold none of the 9 forbidden headers

// A tree that keeps the rules, with dependency lists as `ninja -t deps` prints them. Another
// file of the backend may depend on what the lowering's file may not (the memref operations).
// RUN: %python %S/Inputs/check_layering.py --rules backend --source-root %S/Inputs/layering/clean --deps-file %S/Inputs/layering/deps_clean.txt --require-deps | FileCheck %s --check-prefix=CLEAN
// CLEAN-NOT: ARCHITECTURE VIOLATION
// CLEAN: lib/Systolic/Transforms/RecordDrivenLowering.cpp: its includes and the compiler's dependency list hold none of the 12 forbidden headers
// CLEAN: lib/Systolic/Transforms/MatmulTileLowering.cpp: its includes and the compiler's dependency list hold none of the 9 forbidden headers

// The checker on a tree that breaks the rule three ways: the pass's file includes the
// recognizer's header itself, the lowering's gets the gate's through a header, and the plan's
// includes a RankPartition header.
// RUN: not %python %S/Inputs/check_layering.py --rules backend --source-root %S/Inputs/layering/backend_broken | FileCheck %s --check-prefix=BROKEN
// BROKEN:      ARCHITECTURE VIOLATION: lib/Systolic/Transforms/RecordDrivenLowering.cpp (the lowering of a GEMM from its record) depends on Systolic/NestRecordGate.h
// BROKEN-NEXT: through a header it includes: lib/Systolic/Transforms/RecordDrivenLowering.cpp:1 includes Systolic/RecordDrivenLowering.h; include/Systolic/RecordDrivenLowering.h:1 includes Systolic/NestRecordGate.h
// BROKEN-NEXT: forbidden because it brings the gate that compared a record with what the recognizer found
// BROKEN:      ARCHITECTURE VIOLATION: lib/Systolic/Transforms/LowerFromRecords.cpp (the pass --systolic-lower-from-records) depends on Systolic/AffineMatmulAnalysis.h
// BROKEN-NEXT: through its own #include: lib/Systolic/Transforms/LowerFromRecords.cpp:1 includes Systolic/AffineMatmulAnalysis.h
// BROKEN:      lib/Systolic/Transforms/NestRecordChecks.cpp: its includes hold none of the
// BROKEN:      ARCHITECTURE VIOLATION: lib/Systolic/Transforms/SystolicTilePlan.cpp (the plan of a GEMM on the fleet) depends on Systolic/RankPartition*.h
// BROKEN-NEXT: through its own #include: lib/Systolic/Transforms/SystolicTilePlan.cpp:1 includes Systolic/RankPartitionDomain.h
// BROKEN-NEXT: forbidden because it brings a path built on the recognizer (rank partition)
// BROKEN:      後端檔案不應依賴舊前端（affine 辨識器及其路徑）的標頭

// The lowering's file names a memref operation itself, and gets the arith operations through
// two headers: each chain said hop by hop with its file and line.
// RUN: not %python %S/Inputs/check_layering.py --rules backend --source-root %S/Inputs/layering/low_level | FileCheck %s --check-prefix=LOW
// LOW:      ARCHITECTURE VIOLATION: lib/Systolic/Transforms/RecordDrivenLowering.cpp (the lowering of a GEMM from its record) depends on mlir/Dialect/MemRef/IR/MemRef.h
// LOW-NEXT: through its own #include: lib/Systolic/Transforms/RecordDrivenLowering.cpp:2 includes mlir/Dialect/MemRef/IR/MemRef.h
// LOW-NEXT: forbidden because it brings memref operations
// LOW:      ARCHITECTURE VIOLATION: lib/Systolic/Transforms/RecordDrivenLowering.cpp (the lowering of a GEMM from its record) depends on mlir/Dialect/Arith/IR/Arith.h
// LOW-NEXT: through a header it includes: lib/Systolic/Transforms/RecordDrivenLowering.cpp:1 includes Systolic/RecordDrivenLowering.h; include/Systolic/RecordDrivenLowering.h:1 includes Systolic/NestRecordChecks.h; include/Systolic/NestRecordChecks.h:1 includes mlir/Dialect/Arith/IR/Arith.h
// LOW:      lib/Systolic/Transforms/LowerFromRecords.cpp: its includes hold none of the
// LOW:      底層 IR 細節請封裝進 `MatmulTileLowering`。

// No #include of the project names it and the compiler opened it all the same, through a
// header of MLIR: only the build's list shows that, and it is refused as well. So is a header
// of the legacy frontend that only the build's list has.
// RUN: not %python %S/Inputs/check_layering.py --rules backend --source-root %S/Inputs/layering/clean --deps-file %S/Inputs/layering/deps_memref.txt | FileCheck %s --check-prefix=COMPILER
// COMPILER:      ARCHITECTURE VIOLATION: lib/Systolic/Transforms/RecordDrivenLowering.cpp (the lowering of a GEMM from its record) depends on mlir/Dialect/MemRef/IR/MemRef.h
// COMPILER-NEXT: the compiler opened it for this file's object, though no #include of the file or of this project's headers names it
// COMPILER:      lib/Systolic/Transforms/MatmulTileLowering.cpp: its includes and the compiler's dependency list hold none of the
// RUN: not %python %S/Inputs/check_layering.py --rules backend --source-root %S/Inputs/layering/clean --deps-file %S/Inputs/layering/deps_legacy.txt | FileCheck %s --check-prefix=LEGACYDEP
// LEGACYDEP:      ARCHITECTURE VIOLATION: lib/Systolic/Transforms/SystolicTilePlan.cpp (the plan of a GEMM on the fleet) depends on Systolic/RankPartition*.h
// LEGACYDEP-NEXT: the compiler opened it for this file's object

// What cannot be checked is not passed: a file of the backend is not where the rule says
// (moved or renamed: the rule must follow it), or the build's list is asked for and is stale.
// RUN: not %python %S/Inputs/check_layering.py --rules backend --source-root %S/Inputs/layering/nowhere | FileCheck %s --check-prefix=MOVED
// MOVED: CANNOT CHECK: lib/Systolic/Transforms/RecordDrivenLowering.cpp is not under
// RUN: not %python %S/Inputs/check_layering.py --rules backend --source-root %S/Inputs/layering/clean --deps-file %S/Inputs/layering/deps_stale.txt --require-deps | FileCheck %s --check-prefix=STALE
// STALE: CANNOT CHECK: the compiler's dependency list of lib/Systolic/Transforms/NestRecordChecks.cpp cannot be read: the dependency record of {{.*}}NestRecordChecks.cpp.o is stale
