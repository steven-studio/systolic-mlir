// The backend links without the legacy frontend. systolic-backend-link is an executable of
// the backend's library alone (MLIRSystolicTransforms, registerSystolicPasses): had a file of
// the backend needed a symbol of the recognizer of affine GEMM nests, it would not have
// linked, and this suite would not have been built. It has the pass that lowers from
// records and the FPGA lowering, and none of the legacy frontend's passes, which
// systolic-opt gets from MLIRSystolicLegacyFrontend.
// RUN: systolic-backend-link | FileCheck %s
// CHECK:      systolic-lower-from-records: registered
// CHECK-NEXT: lower-systolic-matmul-tile-to-fpga: registered
// CHECK-NEXT: systolic-declare-fpga-fleet: registered
// CHECK-NEXT: affine-matmul-to-systolic: not registered
// CHECK-NEXT: test-affine-matmul-discovery: not registered
// CHECK-NEXT: test-integer-lattice: not registered

// systolic-opt has both.
// RUN: systolic-opt --help | FileCheck %s --check-prefix=OPT
// OPT-DAG: --affine-matmul-to-systolic
// OPT-DAG: --systolic-lower-from-records
