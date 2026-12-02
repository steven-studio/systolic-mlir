// The passes systolic-opt has, and the ones it must not have. This project is a backend:
// a loop nest's GEMM is lowered from the record gemm-opt writes of it
// (--systolic-lower-from-records), and there is no pass that finds a GEMM. The pass of the
// removed legacy frontend and its two test passes are no options of the tool: a command
// line that names one is refused, so nothing can fall back to them. (The sources are kept
// free of them by architecture_layering.mlir; this is the built tool.)

// RUN: systolic-opt --help | FileCheck %s --check-prefix=HAS
// HAS-DAG: --lower-systolic-matmul-tile-to-fpga
// HAS-DAG: --systolic-binary-search-tile-matmul
// HAS-DAG: --systolic-declare-fpga-fleet
// HAS-DAG: --systolic-lower-from-records
// HAS-DAG: --systolic-fpga-pipeline
// HAS-DAG: --systolic-runtime-to-llvm

// RUN: systolic-opt --help | FileCheck %s --check-prefix=HASNOT
// HASNOT-NOT: affine-matmul-to-systolic
// HASNOT-NOT: test-affine-matmul-discovery
// HASNOT-NOT: test-integer-lattice
// HASNOT-NOT: general-affine
// HASNOT-NOT: kernel-coset
// HASNOT-NOT: generalized-fallback
// HASNOT-NOT: record-driven

// RUN: not systolic-opt --affine-matmul-to-systolic %s -o /dev/null 2>&1 | FileCheck %s --check-prefix=GONE1
// GONE1: Unknown command line argument '--affine-matmul-to-systolic'
// RUN: not systolic-opt --test-affine-matmul-discovery %s -o /dev/null 2>&1 | FileCheck %s --check-prefix=GONE2
// GONE2: Unknown command line argument '--test-affine-matmul-discovery'
// RUN: not systolic-opt --test-integer-lattice %s -o /dev/null 2>&1 | FileCheck %s --check-prefix=GONE3
// GONE3: Unknown command line argument '--test-integer-lattice'

// The options of the lowering from records: its two inputs, both gemm-opt's, and the policy
// of the element-wise nests, off unless asked for.
// RUN: systolic-opt --help | FileCheck %s --check-prefix=OPTIONS
// OPTIONS: --systolic-lower-from-records
// OPTIONS-DAG: --handoff=<string>
// OPTIONS-DAG: --nest-records=<string>
// OPTIONS-DAG: --scalar-elementwise
