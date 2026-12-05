//===- DynamicGemmJit.cpp - A GEMM of symbolic extents, specialized at run time ---------===//
//
// EXPERIMENTAL (branch feat/dynamic-orcjit-hetero): the template of dynamic-strategy=
// orcjit-hetero, the two steps the runtime takes on it for one shape before it compiles, and
// --systolic-specialize-dynamic-gemm, which takes the same steps for tests. What they rest on
// is said in Systolic/DynamicGemmJit.h. The plan and the tiles are the static lowering's own
// (Systolic/MatmulTileLowering.h): nothing here plans or emits a tile of its own.
//
//===----------------------------------------------------------------------===//

#include "Systolic/DynamicGemmJit.h"

#include "Systolic/Passes.h"
#include "Systolic/SystolicDialect.h"
#include "Systolic/SystolicOps.h"
#include "Systolic/SystolicTilePlan.h"

#include "mlir/Dialect/Affine/IR/AffineOps.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/Bufferization/IR/Bufferization.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/Dialect/Tensor/IR/Tensor.h"
#include "mlir/Dialect/Utils/StaticValueUtils.h"
#include "mlir/IR/Diagnostics.h"
#include "mlir/IR/IRMapping.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Pass/Pass.h"

#include "llvm/Support/raw_ostream.h"

#include <map>

using namespace mlir;
using namespace mlir::systolic;

namespace {

constexpr const char *kViewName[3] = {"A", "B", "C"};
constexpr const char *kAxisName = "IJK";
constexpr const char *kExtentName = "MNK";

/// The type of the kernel's A, B and C.
MemRefType viewTypeOf(MLIRContext *context) {
  return MemRefType::get({ShapedType::kDynamic, ShapedType::kDynamic}, Float32Type::get(context));
}

/// `value`, as a refusal names it.
std::string describe(Value value) {
  std::string text;
  llvm::raw_string_ostream os(text);
  if (auto argument = dyn_cast<BlockArgument>(value))
    os << "argument " << argument.getArgNumber() << " of a block of "
       << argument.getOwner()->getParentOp()->getName();
  else
    os << "the result of " << value.getDefiningOp()->getName();
  return text;
}

/// The operation a value is defined at: its defining operation, or the owner of its block.
Operation *definedAt(Value value) {
  if (Operation *op = value.getDefiningOp())
    return op;
  return value.getParentBlock()->getParentOp();
}

/// The template's kernel, or null with the reason.
func::FuncOp kernelOf(ModuleOp templ, std::string &why) {
  MLIRContext *context = templ.getContext();
  auto viewType = viewTypeOf(context);
  Type index = IndexType::get(context);
  const SmallVector<Type, 6> inputs{viewType, viewType, viewType, index, index, index};
  auto kernel = templ.lookupSymbol<func::FuncOp>(kDynamicGemmJitKernel);
  if (!kernel || kernel.isExternal() || kernel.getNumResults() != 0 ||
      !llvm::equal(kernel.getFunctionType().getInputs(), inputs)) {
    why = std::string("the template has no kernel @") + kDynamicGemmJitKernel +
          "(memref<?x?xf32>, memref<?x?xf32>, memref<?x?xf32>, index, index, index)";
    return nullptr;
  }
  return kernel;
}

/// The stamped nest of a kernel: its loop at each depth, and the depths of I, J and K.
struct StampedNest {
  Operation *outer = nullptr;
  std::array<Operation *, 3> loops{nullptr, nullptr, nullptr};
  std::array<unsigned, 3> depth{0, 1, 2};
};

LogicalResult findStampedNest(func::FuncOp kernel, StampedNest &nest, std::string &why) {
  SmallVector<Operation *> stamped;
  kernel.walk([&](Operation *op) {
    if (op->hasAttr(kDynamicGemmJitStamp))
      stamped.push_back(op);
  });
  if (stamped.size() != 1) {
    why = "the template's kernel has " + std::to_string(stamped.size()) + " stamped nest(s), and has one";
    return failure();
  }
  nest.outer = stamped.front();
  auto depth = nest.outer->getAttrOfType<DenseI64ArrayAttr>(kDynamicGemmJitStamp);
  std::array<bool, 3> seen{false, false, false};
  for (unsigned a = 0; depth && depth.size() == 3 && a < 3; ++a) {
    const int64_t d = depth[a];
    if (d < 0 || d > 2 || seen[d])
      break;
    seen[d] = true;
    nest.depth[a] = unsigned(d);
  }
  if (!seen[0] || !seen[1] || !seen[2]) {
    why = "the stamp is not the depths of the loops of I, J and K";
    return failure();
  }
  nest.loops[0] = nest.outer;
  for (unsigned d = 0; d < 3; ++d) {
    Operation *loop = nest.loops[d];
    if (!isa<scf::ForOp, affine::AffineForOp>(loop)) {
      why = "the stamped nest is not three scf.for or affine.for loops";
      return failure();
    }
    if (d == 2)
      break;
    // A perfect nest: the body of each outer loop holds one loop and its terminator.
    Operation *inner = nullptr;
    size_t ops = 0;
    for (Operation &op : loop->getRegion(0).front()) {
      ++ops;
      if (isa<scf::ForOp, affine::AffineForOp>(op))
        inner = &op;
    }
    if (!inner || ops != 2) {
      why = "the stamped nest is not a perfect nest of three loops";
      return failure();
    }
    nest.loops[d + 1] = inner;
  }
  return success();
}

/// Lower bound, upper bound and step of `loop` where all three are constants.
std::optional<std::array<int64_t, 3>> constantBounds(Operation *loop) {
  if (auto f = dyn_cast<scf::ForOp>(loop)) {
    std::optional<int64_t> lower = getConstantIntValue(f.getLowerBound());
    std::optional<int64_t> upper = getConstantIntValue(f.getUpperBound());
    std::optional<int64_t> step = getConstantIntValue(f.getStep());
    if (lower && upper && step)
      return std::array<int64_t, 3>{*lower, *upper, *step};
    return std::nullopt;
  }
  auto f = cast<affine::AffineForOp>(loop);
  auto fold = [](AffineMap map, ValueRange operands) -> std::optional<int64_t> {
    if (map.getNumResults() != 1)
      return std::nullopt;
    SmallVector<Attribute> constants;
    for (Value operand : operands) {
      std::optional<int64_t> constant = getConstantIntValue(operand);
      if (!constant)
        return std::nullopt;
      constants.push_back(IntegerAttr::get(IndexType::get(map.getContext()), *constant));
    }
    SmallVector<Attribute> results;
    if (failed(map.constantFold(constants, results)) || results.size() != 1)
      return std::nullopt;
    auto result = dyn_cast<IntegerAttr>(results.front());
    return result ? std::optional<int64_t>(result.getInt()) : std::nullopt;
  };
  std::optional<int64_t> lower = fold(f.getLowerBoundMap(), f.getLowerBoundOperands());
  std::optional<int64_t> upper = fold(f.getUpperBoundMap(), f.getUpperBoundOperands());
  if (lower && upper)
    return std::array<int64_t, 3>{*lower, *upper, f.getStepAsInt()};
  return std::nullopt;
}

} // namespace

FailureOr<std::string> mlir::systolic::buildDynamicGemmJitTemplate(const DynamicExtentTiles &g, StringRef where,
                                                                   const DynamicGemmJitOptions &options,
                                                                   std::string &why) {
  Operation *anchor = g.anchor;
  MLIRContext *context = anchor->getContext();
  auto module = anchor->getParentOfType<ModuleOp>();
  auto viewType = viewTypeOf(context);
  for (unsigned x = 0; x < 3; ++x)
    if (!memref::CastOp::areCastCompatible(TypeRange{g.memref[x].getType()}, TypeRange{viewType})) {
      why = std::string("the root of ") + kViewName[x] + " does not cast to memref<?x?xf32>, the kernel's " +
            kViewName[x];
      return failure();
    }
  for (unsigned a = 0; a < 3; ++a)
    if (g.upper[a] && anchor->isAncestor(definedAt(g.upper[a]))) {
      why = std::string("the value the loop of ") + kAxisName[a] + " runs to is defined inside the nest";
      return failure();
    }

  Location loc = UnknownLoc::get(context);
  OwningOpRef<ModuleOp> templ = ModuleOp::create(loc);
  OpBuilder builder(context);
  builder.setInsertionPointToEnd(templ->getBody());
  // The fleet, as the module declares it.
  size_t devices = 0;
  module.walk([&](DeviceOp device) {
    builder.clone(*device.getOperation());
    ++devices;
  });
  if (devices == 0) {
    why = "the module declares no systolic.device, and the plan at run time is over the module's fleet";
    return failure();
  }
  // The kernel: A, B, C, M, N, K.
  Type index = builder.getIndexType();
  auto kernel = func::FuncOp::create(builder, loc, kDynamicGemmJitKernel,
                                     builder.getFunctionType({viewType, viewType, viewType, index, index, index}, {}));
  kernel->setAttr(LLVM::LLVMDialect::getEmitCWrapperAttrName(), builder.getUnitAttr());
  Block *body = kernel.addEntryBlock();
  builder.setInsertionPointToStart(body);
  IRMapping map;
  for (unsigned x = 0; x < 3; ++x) {
    if (map.contains(g.memref[x]))
      continue; // A root read as two operands: the first argument stands for it.
    Value argument = body->getArgument(x);
    if (g.memref[x].getType() != viewType)
      argument = memref::CastOp::create(builder, loc, g.memref[x].getType(), argument);
    map.map(g.memref[x], argument);
  }
  for (unsigned a = 0; a < 3; ++a)
    if (g.upper[a] && !map.contains(g.upper[a]))
      map.map(g.upper[a], body->getArgument(3 + a));
  // Whatever else the nest reads from outside itself must be a constant: copied in.
  std::string stray;
  anchor->walk([&](Operation *op) {
    for (Value operand : op->getOperands()) {
      if (map.contains(operand) || anchor->isAncestor(definedAt(operand)))
        continue;
      Operation *def = operand.getDefiningOp();
      if (def && def->hasTrait<OpTrait::ConstantLike>() && def->getNumOperands() == 0 && def->getNumRegions() == 0) {
        builder.clone(*def, map);
        continue;
      }
      if (stray.empty())
        stray = describe(operand);
    }
  });
  if (!stray.empty()) {
    why = "the nest reads " + stray +
          ", defined outside it, which is neither A, B, C, a value a loop runs to nor a constant, and the "
          "template is made of the nest alone";
    return failure();
  }
  Operation *copy = builder.clone(*anchor, map);
  copy->setAttr(kDynamicGemmJitStamp,
                builder.getDenseI64ArrayAttr({int64_t(g.depth[0]), int64_t(g.depth[1]), int64_t(g.depth[2])}));
  func::ReturnOp::create(builder, loc);
  SmallVector<NamedAttribute> fields{
      builder.getNamedAttr("scheme", builder.getStringAttr(kDynamicGemmJitScheme)),
      builder.getNamedAttr("nest", builder.getStringAttr(where)),
      builder.getNamedAttr("cost_model", builder.getStringAttr(options.costModel)),
      builder.getNamedAttr("operand_path", builder.getStringAttr(options.operandPath)),
      builder.getNamedAttr("shared_read_bytes_per_cycle", builder.getF64FloatAttr(options.sharedReadBytesPerCycle))};
  (*templ)->setAttr(kDynamicGemmJitModuleAttr, builder.getDictionaryAttr(fields));

  std::string diagnostics;
  {
    ScopedDiagnosticHandler capture(context, [&](Diagnostic &diagnostic) {
      diagnostics += (diagnostics.empty() ? "" : "; ") + diagnostic.str();
      return success();
    });
    if (failed(verify(*templ))) {
      why = "the template does not verify: " + diagnostics;
      return failure();
    }
  }
  std::string text;
  llvm::raw_string_ostream os(text);
  templ->print(os);
  os.flush();
  return text;
}

LogicalResult mlir::systolic::checkDynamicGemmJitCallee(ModuleOp module, std::string &why) {
  Operation *existing = SymbolTable::lookupSymbolIn(module, kDynamicGemmJitCallee);
  if (!existing)
    return success();
  auto function = dyn_cast<func::FuncOp>(existing);
  if (function && function.isExternal() && function.isPrivate() &&
      function->hasAttr(LLVM::LLVMDialect::getEmitCWrapperAttrName()) &&
      function.getFunctionType() == dynamicExtentJitCalleeType(module.getContext()))
    return success();
  why = std::string("the module has a symbol @") + kDynamicGemmJitCallee +
        " of its own, which a call of the runtime's entry point would reach in its place";
  return failure();
}

size_t mlir::systolic::eraseFleetCopiedToTemplates(ModuleOp module) {
  bool tileLeft = false;
  module.walk([&](MatmulTileOp) {
    tileLeft = true;
    return WalkResult::interrupt();
  });
  if (tileLeft)
    return 0;
  SmallVector<DeviceOp> devices;
  module.walk([&](DeviceOp device) { devices.push_back(device); });
  for (DeviceOp device : devices)
    device.erase();
  return devices.size();
}

FailureOr<DynamicGemmJitOptions> mlir::systolic::readDynamicGemmJitOptions(ModuleOp templ, std::string &why) {
  auto fields = templ->getAttrOfType<DictionaryAttr>(kDynamicGemmJitModuleAttr);
  auto scheme = fields ? fields.getAs<StringAttr>("scheme") : StringAttr();
  if (!scheme || scheme.getValue() != kDynamicGemmJitScheme) {
    why = std::string("the module is no template of ") + kDynamicGemmJitScheme;
    return failure();
  }
  auto costModel = fields.getAs<StringAttr>("cost_model");
  auto operandPath = fields.getAs<StringAttr>("operand_path");
  auto shared = fields.getAs<FloatAttr>("shared_read_bytes_per_cycle");
  if (!costModel || !operandPath || !shared) {
    why = "the template's options are incomplete (cost_model, operand_path, shared_read_bytes_per_cycle)";
    return failure();
  }
  DynamicGemmJitOptions options;
  options.costModel = costModel.getValue().str();
  options.operandPath = operandPath.getValue().str();
  options.sharedReadBytesPerCycle = shared.getValueAsDouble();
  return options;
}

LogicalResult mlir::systolic::materializeDynamicGemmExtents(ModuleOp templ, std::array<int64_t, 3> extents,
                                                            std::string &why) {
  func::FuncOp kernel = kernelOf(templ, why);
  if (!kernel)
    return failure();
  for (unsigned a = 0; a < 3; ++a)
    if (extents[a] < 1) {
      why = std::string(1, kExtentName[a]) + " = " + std::to_string(extents[a]) +
            ", and the kernel runs where every extent is at least 1 (the run-time test)";
      return failure();
    }
  OpBuilder builder = OpBuilder::atBlockBegin(&kernel.getBody().front());
  for (unsigned a = 0; a < 3; ++a) {
    BlockArgument argument = kernel.getArgument(3 + a);
    if (argument.use_empty())
      continue;
    Value constant = arith::ConstantIndexOp::create(builder, argument.getLoc(), extents[a]);
    argument.replaceAllUsesWith(constant);
  }
  return success();
}

LogicalResult mlir::systolic::specializeDynamicGemm(ModuleOp templ, std::array<int64_t, 3> extents,
                                                    DynamicGemmJitPlan &out, std::string &why, bool &hardError) {
  hardError = false;
  FailureOr<DynamicGemmJitOptions> options = readDynamicGemmJitOptions(templ, why);
  if (failed(options))
    return failure();
  func::FuncOp kernel = kernelOf(templ, why);
  if (!kernel)
    return failure();
  StampedNest nest;
  if (failed(findStampedNest(kernel, nest, why)))
    return failure();
  // The nest's loops must now run over the box of this shape, and nothing else.
  for (unsigned a = 0; a < 3; ++a) {
    std::optional<std::array<int64_t, 3>> bounds = constantBounds(nest.loops[nest.depth[a]]);
    if (!bounds || (*bounds)[0] != 0 || (*bounds)[2] != 1 || (*bounds)[1] != extents[a]) {
      why = std::string("the loop of ") + kAxisName[a] + " of the stamped nest does not run from 0 by 1 to " +
            std::to_string(extents[a]) + " (" + kExtentName[a] + " is not materialized as that constant)";
      return failure();
    }
  }
  FailureOr<SystolicFleet> fleet = collectSystolicFleet(templ);
  if (failed(fleet)) {
    hardError = true;
    return failure();
  }
  if (fleet->resources.empty()) {
    why = "the template declares no systolic.device";
    return failure();
  }
  const int64_t M = extents[0], N = extents[1], K = extents[2];
  std::optional<SystolicTilePlan> plan;
  size_t regions = 0;
  if (failed(planMatmulTiles(nest.outer, M, N, K, *fleet, options->sharedReadBytesPerCycle, options->costModel,
                             options->operandPath, plan, regions, why, hardError)))
    return failure();

  // The views of the box, at offset 0, and the static lowering's tiles over them.
  OpBuilder builder(nest.outer);
  Location loc = nest.outer->getLoc();
  const int64_t sizes[3][2] = {{M, K}, {K, N}, {M, N}};
  std::array<Value, 3> view, tensor;
  for (unsigned x = 0; x < 3; ++x) {
    SmallVector<OpFoldResult, 2> offsets{builder.getIndexAttr(0), builder.getIndexAttr(0)};
    SmallVector<OpFoldResult, 2> size{builder.getIndexAttr(sizes[x][0]), builder.getIndexAttr(sizes[x][1])};
    SmallVector<OpFoldResult, 2> strides{builder.getIndexAttr(1), builder.getIndexAttr(1)};
    view[x] = memref::SubViewOp::create(builder, loc, kernel.getArgument(x), offsets, size, strides);
    auto tensorType = RankedTensorType::get({sizes[x][0], sizes[x][1]}, builder.getF32Type());
    tensor[x] = bufferization::ToTensorOp::create(builder, loc, tensorType, view[x], /*restrict=*/true,
                                                  /*writable=*/x == 2);
  }
  int64_t nextGemmIndex = nextSystolicGemmIndex(templ);
  Value result = emitMatmulTiles(builder, loc, tensor[0], tensor[1], tensor[2], M, N, K, plan, *fleet, nextGemmIndex);
  writeBackMatmulResult(builder, loc, result, view[2]);
  nest.outer->erase();

  out = DynamicGemmJitPlan();
  out.extents = extents;
  out.regions = regions;
  if (plan) {
    out.makespan = plan->optimization.makespan;
    out.blocks = plan->blocks.size();
  }
  std::map<std::string, size_t> tiles;
  kernel.walk([&](MatmulTileOp tile) {
    if (std::optional<StringRef> device = tile.getDevice())
      ++tiles[device->str()];
  });
  templ.walk([&](DeviceOp device) {
    const std::string name = device.getSymName().str();
    out.tilesPerDevice.emplace_back(name, tiles[name]);
  });
  return success();
}

// --------------------------------------------------------------------------------------
// --systolic-specialize-dynamic-gemm
// --------------------------------------------------------------------------------------

namespace {

struct SpecializeDynamicGemmPass : public PassWrapper<SpecializeDynamicGemmPass, OperationPass<ModuleOp>> {
  MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(SpecializeDynamicGemmPass)

  SpecializeDynamicGemmPass() = default;
  SpecializeDynamicGemmPass(const SpecializeDynamicGemmPass &other) : PassWrapper(other) {}

  StringRef getArgument() const final { return "systolic-specialize-dynamic-gemm"; }
  StringRef getDescription() const final {
    return "EXPERIMENTAL. On a template of dynamic-strategy=orcjit-hetero (Systolic/DynamicGemmJit.h), the "
           "steps the runtime takes for one shape before it compiles: M, N and K as constants, then the "
           "static lowering's plan over the template's fleet and its tiles in place of the stamped nest";
  }

  Option<int64_t> m{*this, "m", llvm::cl::desc("M of the run, at least 1"), llvm::cl::init(0)};
  Option<int64_t> n{*this, "n", llvm::cl::desc("N of the run, at least 1"), llvm::cl::init(0)};
  Option<int64_t> k{*this, "k", llvm::cl::desc("K of the run, at least 1"), llvm::cl::init(0)};
  Option<bool> report{*this, "report",
                      llvm::cl::desc("Emit a remark with the plan: its regions, its makespan and the tiles "
                                     "of each device"),
                      llvm::cl::init(false)};

  void getDependentDialects(DialectRegistry &registry) const override {
    registry.insert<affine::AffineDialect, arith::ArithDialect, bufferization::BufferizationDialect,
                    func::FuncDialect, memref::MemRefDialect, scf::SCFDialect, tensor::TensorDialect,
                    SystolicDialect>();
  }

  void runOnOperation() override {
    ModuleOp templ = getOperation();
    const std::array<int64_t, 3> extents{m.getValue(), n.getValue(), k.getValue()};
    std::string why;
    // As the runtime: the scheme first, before anything of the module is read as a template.
    if (failed(readDynamicGemmJitOptions(templ, why)) || failed(materializeDynamicGemmExtents(templ, extents, why))) {
      templ.emitError() << "systolic-specialize-dynamic-gemm: " << why;
      return signalPassFailure();
    }
    DynamicGemmJitPlan plan;
    bool hardError = false;
    if (failed(specializeDynamicGemm(templ, extents, plan, why, hardError))) {
      if (!hardError)
        templ.emitError() << "systolic-specialize-dynamic-gemm: " << why;
      return signalPassFailure();
    }
    if (report) {
      auto remark = templ.emitRemark() << "GEMM " << extents[0] << "x" << extents[1] << "x" << extents[2]
                                       << " specialized as " << plan.regions << " exact region(s) on "
                                       << plan.tilesPerDevice.size() << " accelerator(s): makespan = "
                                       << plan.makespan << " cycles, " << plan.blocks
                                       << " output block(s); tiles per device:";
      for (const auto &[device, tiles] : plan.tilesPerDevice)
        remark << " @" << device << " " << tiles;
    }
  }
};

} // namespace

std::unique_ptr<Pass> mlir::systolic::createSpecializeDynamicGemmPass() {
  return std::make_unique<SpecializeDynamicGemmPass>();
}

void mlir::systolic::registerSpecializeDynamicGemmPass() { PassRegistration<SpecializeDynamicGemmPass>(); }
