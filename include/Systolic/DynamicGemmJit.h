//===- DynamicGemmJit.h - A GEMM of symbolic extents, specialized at run time -*- C++ -*-===//
//
// EXPERIMENTAL (branch feat/dynamic-orcjit-hetero). The second strategy for a GEMM whose
// loops run to values of the run (a record with gemm.dynamic_bounds,
// Systolic/DynamicExtentLowering.h), asked for with
// --systolic-lower-from-records="... dynamic-strategy=orcjit-hetero". The first, the
// default (dynamic-strategy=tiles), emits tiles of dynamic-tile^3 at compile time and is not
// changed by any of this.
//
// Compile time (the lowering from records, after the nest's record has been read and the
// nest compared with it by analyzeDynamicExtentNest, and after the alias gate and the
// floating-point policy):
//
//   the template   a module of its own, printed to text: a copy of the module's
//                  systolic.device fleet, the planner's options (kDynamicGemmJitModuleAttr),
//                  and the kernel
//                    func.func @systolic_jit_kernel(%A, %B, %C : memref<?x?xf32>,
//                                                   %M, %N, %K : index)
//                  whose body is a copy of the nest itself, its roots read from %A, %B and %C
//                  and every loop that ran to a value of the run running to %M, %N or %K. The
//                  copy's outermost loop is stamped (kDynamicGemmJitStamp) with the depths of
//                  the loops of I, J and K, as the record's reading found them: the stamp is
//                  what says that the copy is the GEMM C[i][j] += A[i][k] * B[k][j]; nothing
//                  at run time reads that from the body again.
//   the call       under the run-time test the default strategy uses (every extent of the
//                  run at least 1, the record's guard, the six extents the views need), one
//                  call of kDynamicGemmJitCallee with A, B, C, M, N, K and the template's
//                  bytes (emitDynamicExtentJitCall, Systolic/MatmulTileLowering.h); where the
//                  test fails, or the call returns non-zero (the runtime did not run the
//                  GEMM), the nest as written.
//
// Run time (the runtime library, runtime/orcjit/systolic_orcjit.h), once per (template, M, N,
// K), the result cached:
//
//   1. a copy of the template, and in it %M, %N and %K replaced by arith.constant of the
//      run's values (materializeDynamicGemmExtents): the copy of the nest now runs to
//      constants;
//   2. the stamped nest replaced by the static lowering's own plan and tiles
//      (specializeDynamicGemm): planMatmulTiles over the M x N x K box, which is
//      planSystolicMatmul, the binary-search decomposition over the fleet that
//      --systolic-binary-search-tile-matmul and the lowering of a nest from its record both
//      use, its tiles proven an exact partition of the box; then emitMatmulTiles on views of
//      A, B and C of the run's sizes;
//   3. --lower-systolic-matmul-tile-to-fpga and --systolic-runtime-to-llvm, and MLIR's
//      ExecutionEngine.
//
// What is not done at run time: the record's reading (Systolic/NestRecordLowering.h). The
// record is bound to the nest as written (Systolic/NestBinding.h); the copy with constants is
// another nest, and a record of it would have to come from gemm-opt's checkers, which no part
// of this project runs. The specialized GEMM rests on exactly what the default strategy's
// tiles rest on (Systolic/DynamicExtentLowering.h): the record's in-bounds claim under its
// runtime guard, at every value of the extents, and the compile-time reading of the nest as
// one multiply-accumulate C[i][j] += A[i][k] * B[k][j] in f32, the same at every extent.
// Outside the record's scope the checkers' own claims (the ordered fold, Theorem 13) say
// nothing, as for the tiles.
//
//===----------------------------------------------------------------------===//

#ifndef SYSTOLIC_DYNAMICGEMMJIT_H
#define SYSTOLIC_DYNAMICGEMMJIT_H

#include "Systolic/MatmulTileLowering.h"

#include "mlir/IR/BuiltinOps.h"
#include "mlir/Support/LLVM.h"

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace mlir {
namespace systolic {

/// The scheme of a template: a runtime reads it before anything else.
constexpr const char *kDynamicGemmJitScheme = "systolic-orcjit-hetero/1";
/// The runtime entry point the compiled program calls (runtime/orcjit/systolic_orcjit.h).
constexpr const char *kDynamicGemmJitCallee = "systolic_orcjit_hetero_gemm";
/// The kernel of a template.
constexpr const char *kDynamicGemmJitKernel = "systolic_jit_kernel";
/// The attribute on the template's copy of the nest: the depths of the loops of I, J, K.
constexpr const char *kDynamicGemmJitStamp = "systolic.jit.gemm";
/// The template module's attribute: the scheme, the nest's place, the planner's options.
constexpr const char *kDynamicGemmJitModuleAttr = "systolic.jit.template";

/// What the run-time plan takes from the compile-time options (RecordDrivenOptions).
struct DynamicGemmJitOptions {
  /// Cost model and operand path, each v1 or v2, and the read bandwidth the arrays' fills
  /// share, in bytes per cycle (0: every array fills independently).
  std::string costModel = "v2";
  std::string operandPath = "v1";
  double sharedReadBytesPerCycle = 0.0;
};

/// The template of the GEMM `g` (filled in by analyzeDynamicExtentNest) as text, with a copy of
/// the systolic.device ops of the module around the nest. `where` names the nest. Fails, with
/// the reason in `why`, where the module declares no device, a root of `g` does not cast to
/// memref<?x?xf32>, a value a loop runs to is defined inside the nest, or the nest reads a value
/// defined outside it that is no root, no value a loop runs to and no constant (the copy could
/// not be made of the nest alone). Changes nothing in the module.
FailureOr<std::string> buildDynamicGemmJitTemplate(const DynamicExtentTiles &g, StringRef where,
                                                   const DynamicGemmJitOptions &options,
                                                   std::string &why);

/// Whether a call of the runtime's entry point kDynamicGemmJitCallee may be emitted in
/// `module`: no symbol of the module has that name, or the one that has it is the declaration
/// emitDynamicExtentJitCall makes (func.func, private, external, llvm.emit_c_interface,
/// dynamicExtentJitCalleeType). A function of the program's own of that name would be called
/// in place of the runtime: refused, with the reason in `why`.
LogicalResult checkDynamicGemmJitCallee(ModuleOp module, std::string &why);

/// After the lowering from records has emitted a call of the runtime for some GEMM: the
/// module's systolic.device ops erased where no systolic.matmul_tile of the module is left to
/// refer to one. Each template holds its own copy of the fleet, and
/// --lower-systolic-matmul-tile-to-fpga erases the fleet only where it lowers tiles
/// (TileMatmulForFpga.cpp), so a module of runtime calls alone would keep ops no translation
/// to LLVM IR knows. Returns how many it erased (none where a tile is left).
size_t eraseFleetCopiedToTemplates(ModuleOp module);

/// The template's options (its module attribute), or failure with the reason.
FailureOr<DynamicGemmJitOptions> readDynamicGemmJitOptions(ModuleOp templ, std::string &why);

/// Step 1 at run time: in the template's kernel, %M, %N and %K replaced by arith.constant of
/// `extents` (M, N, K), each at least 1. The kernel keeps its six arguments.
LogicalResult materializeDynamicGemmExtents(ModuleOp templ, std::array<int64_t, 3> extents,
                                            std::string &why);

/// What step 2 decided for one shape.
struct DynamicGemmJitPlan {
  std::array<int64_t, 3> extents{0, 0, 0};
  /// The tiles (systolic.matmul_tile, one per invocation of a device), and how many of them
  /// are on each device of the fleet, in the order the module declares the devices.
  size_t regions = 0;
  std::vector<std::pair<std::string, size_t>> tilesPerDevice;
  /// The cost model's predicted makespan of the plan, in cycles; its output blocks.
  int64_t makespan = 0;
  size_t blocks = 0;
};

/// Step 2 at run time: the stamped copy of the nest, whose loops now run from 0 by 1 to
/// constants that must be `extents`, replaced by the plan and the tiles of the static lowering
/// (planMatmulTiles, emitMatmulTiles, writeBackMatmulResult) on views of the kernel's A, B and
/// C of those sizes, at offset 0. A failure is a refusal with the reason in `why`, or, with
/// `hardError`, a failure the planner has reported as a diagnostic.
LogicalResult specializeDynamicGemm(ModuleOp templ, std::array<int64_t, 3> extents,
                                    DynamicGemmJitPlan &plan, std::string &why, bool &hardError);

} // namespace systolic
} // namespace mlir

#endif // SYSTOLIC_DYNAMICGEMMJIT_H
