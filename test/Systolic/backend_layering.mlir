// The backend kept apart from the legacy frontend, by the same check as
// architecture_layering.mlir with its second set of rules (Inputs/check_layering.py,
// --rules backend). The files that lower a GEMM from its verified record
// (--systolic-lower-from-records) and the steps every lowering shares must not depend on the
// recognizer of affine GEMM nests (Systolic/AffineMatmulAnalysis.h), on its partitioner, on a
// path built on it (the general affine and kernel-coset paths, every RankPartition header),
// on the records mode that asks the recognizer first, or on the gate that compares a record
// with what the recognizer found: neither by an #include of their own, nor through a header
// they include, nor in the list of headers the compiler opened for their objects. The file
// that holds the lowering itself names no affine, arith or memref operation either.

// The tree and this build. A build whose dependency lists cannot be read is not passed.
// RUN: %python %S/Inputs/check_layering.py --rules backend --source-root %S/../.. --find-build-root-from %t --require-deps | FileCheck %s --check-prefix=TREE
// TREE-NOT: ARCHITECTURE VIOLATION
// TREE: lib/Systolic/Transforms/RecordDrivenLowering.cpp: its includes and the compiler's dependency list hold none of the {{[0-9]+}} forbidden headers
// TREE: lib/Systolic/Transforms/LowerFromRecords.cpp: its includes and the compiler's dependency list hold none of the {{[0-9]+}} forbidden headers
// TREE: lib/Systolic/Transforms/NestRecordChecks.cpp: its includes and the compiler's dependency list hold none of the {{[0-9]+}} forbidden headers
// TREE: lib/Systolic/Transforms/NestRecordLowering.cpp: its includes and the compiler's dependency list hold none of the {{[0-9]+}} forbidden headers
// TREE: lib/Systolic/Transforms/MatmulTileLowering.cpp: its includes and the compiler's dependency list hold none of the {{[0-9]+}} forbidden headers
// TREE: lib/Systolic/Transforms/SystolicTilePlan.cpp: its includes and the compiler's dependency list hold none of the {{[0-9]+}} forbidden headers

// The checker on a tree that breaks the rule both ways: the pass's file includes the
// recognizer's header itself, and the lowering's gets the gate's through a header.
// RUN: not %python %S/Inputs/check_layering.py --rules backend --source-root %S/Inputs/layering/backend_broken | FileCheck %s --check-prefix=BROKEN
// BROKEN:      ARCHITECTURE VIOLATION: lib/Systolic/Transforms/RecordDrivenLowering.cpp (the lowering of a GEMM from its record) depends on Systolic/NestRecordGate.h
// BROKEN-NEXT: through a header it includes: lib/Systolic/Transforms/RecordDrivenLowering.cpp:1 includes Systolic/RecordDrivenLowering.h; include/Systolic/RecordDrivenLowering.h:1 includes Systolic/NestRecordGate.h
// BROKEN-NEXT: forbidden because it brings the gate that compares a record with what the recognizer found
// BROKEN:      後端檔案不應依賴舊前端（affine 辨識器及其路徑）的標頭
// BROKEN:      ARCHITECTURE VIOLATION: lib/Systolic/Transforms/LowerFromRecords.cpp (the pass --systolic-lower-from-records) depends on Systolic/AffineMatmulAnalysis.h
// BROKEN-NEXT: through its own #include: lib/Systolic/Transforms/LowerFromRecords.cpp:1 includes Systolic/AffineMatmulAnalysis.h
// BROKEN:      lib/Systolic/Transforms/NestRecordChecks.cpp: its includes hold none of the

// A file of the backend that is not where the rule says is not passed.
// RUN: not %python %S/Inputs/check_layering.py --rules backend --source-root %S/Inputs/layering/nowhere | FileCheck %s --check-prefix=MOVED
// MOVED: CANNOT CHECK: lib/Systolic/Transforms/RecordDrivenLowering.cpp is not under
