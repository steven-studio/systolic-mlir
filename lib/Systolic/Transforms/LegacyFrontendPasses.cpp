//===- LegacyFrontendPasses.cpp - The passes of the legacy frontend --------===//
//
// The recognizer of affine GEMM nests and everything built on it (MLIRSystolicLegacyFrontend):
// --affine-matmul-to-systolic with its paths, and the two test passes of the recognizer and
// of its lattice. They are registered apart from the backend's passes
// (registerSystolicPasses), which do not need them.
//
//===----------------------------------------------------------------------===//

#include "Systolic/Passes.h"

void mlir::systolic::registerSystolicLegacyFrontendPasses() {
  registerAffineMatmulToSystolicPass();
  registerTestAffineMatmulDiscoveryPass();
  registerTestIntegerLatticePass();
}
