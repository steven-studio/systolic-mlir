//===- systolic-backend-link.cpp - The backend links without the frontend --===//
//
// An executable of the backend's passes alone (MLIRSystolicTransforms, registered by
// registerSystolicPasses): it is linked with nothing of the legacy frontend
// (MLIRSystolicLegacyFrontend), so the build fails here when a file of the backend comes to
// need a symbol of the recognizer of affine GEMM nests. It prints the passes it has, which
// test/Systolic/backend_link.mlir compares.
//
//===----------------------------------------------------------------------===//

#include "Systolic/Passes.h"

#include "mlir/Pass/PassRegistry.h"
#include "llvm/Support/raw_ostream.h"

int main() {
  mlir::systolic::registerSystolicPasses();
  for (const char *name : {"systolic-lower-from-records", "lower-systolic-matmul-tile-to-fpga",
                           "systolic-declare-fpga-fleet", "affine-matmul-to-systolic",
                           "test-affine-matmul-discovery", "test-integer-lattice"})
    llvm::outs() << name << ": " << (mlir::PassInfo::lookup(name) ? "registered" : "not registered") << "\n";
  return 0;
}
