#include "Systolic/Passes.h"
int main() {
  mlir::systolic::registerSystolicPasses();
  mlir::systolic::registerSystolicLegacyFrontendPasses();
  return 0;
}
