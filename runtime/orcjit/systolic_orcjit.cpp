//===- systolic_orcjit.cpp - The runtime of dynamic-strategy=orcjit-hetero --------------===//
//
// EXPERIMENTAL (branch feat/dynamic-orcjit-hetero). See systolic_orcjit.h for what it does,
// and include/Systolic/DynamicGemmJit.h for what the specialized GEMM rests on. The steps of
// a compilation are the compiler's own: materializeDynamicGemmExtents and
// specializeDynamicGemm (the static lowering's planMatmulTiles and emitMatmulTiles), then
// createTileMatmulForFpgaPass() and buildSystolicRuntimeToLLVMPipeline, as
// `systolic-opt --lower-systolic-matmul-tile-to-fpga --systolic-runtime-to-llvm` runs them
// (test/e2e/affine_c/run_dyn_bounds.sh), then MLIR's ExecutionEngine set up as
// tools/systolic-matmul does it.
//
//===----------------------------------------------------------------------===//

#include "systolic_orcjit.h"

#include "Systolic/DynamicGemmJit.h"
#include "Systolic/Passes.h"

#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/ExecutionEngine/CRunnerUtils.h"
#include "mlir/ExecutionEngine/ExecutionEngine.h"
#include "mlir/ExecutionEngine/OptUtils.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Diagnostics.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/Interfaces/CallInterfaces.h"
#include "mlir/Parser/Parser.h"
#include "mlir/Pass/PassManager.h"
#include "mlir/Target/LLVMIR/Dialect/Builtin/BuiltinToLLVMIRTranslation.h"
#include "mlir/Target/LLVMIR/Dialect/LLVMIR/LLVMToLLVMIRTranslation.h"

#include "llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h"
#include "llvm/ExecutionEngine/Orc/Mangling.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/raw_ostream.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <dlfcn.h>
#include <pthread.h>

using namespace mlir;

namespace {

using Clock = std::chrono::steady_clock;

uint64_t nanosSince(Clock::time_point start) {
  return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
}

/// The compiled kernel's C interface, _mlir_ciface_systolic_jit_kernel.
using KernelFn = void (*)(systolic_orcjit_memref_f32_2d *, systolic_orcjit_memref_f32_2d *,
                          systolic_orcjit_memref_f32_2d *, int64_t, int64_t, int64_t);

/// One shape of one template: compiled, or refused with the reason.
struct Shape {
  std::unique_ptr<ExecutionEngine> engine;
  KernelFn kernel = nullptr;
  std::string error;
  mlir::systolic::DynamicGemmJitPlan plan;
  uint64_t runtimeCalls = 0;
  uint64_t specializeNs = 0, lowerNs = 0, jitNs = 0;
};

struct Runtime {
  std::mutex mutex;
  std::unique_ptr<MLIRContext> context;
  /// Each template, parsed once, by the address and the size of its bytes.
  std::map<std::pair<const void *, int64_t>, OwningOpRef<ModuleOp>> templates;
  /// The shape cache: (the template's address and size, M, N, K).
  std::map<std::tuple<const void *, int64_t, int64_t, int64_t, int64_t>, std::unique_ptr<Shape>> shapes;
  systolic_orcjit_stats_t stats{};
  systolic_orcjit_call_t last{};
  bool verbose = false;
  std::string dumpDir;
};

/// Never destroyed: compiled code may run until the process ends.
Runtime &runtime() {
  static Runtime *instance = [] {
    auto *r = new Runtime();
    const char *verbose = std::getenv("SYSTOLIC_ORCJIT_VERBOSE");
    r->verbose = verbose && *verbose && std::strcmp(verbose, "0") != 0;
    if (const char *dump = std::getenv("SYSTOLIC_ORCJIT_DUMP_DIR"))
      r->dumpDir = dump;
    return r;
  }();
  return *instance;
}

MLIRContext &contextOf(Runtime &rt) {
  if (!rt.context) {
    llvm::InitializeNativeTarget();
    llvm::InitializeNativeTargetAsmPrinter();
    DialectRegistry registry;
    mlir::systolic::registerSystolicPipelineDialects(registry);
    registerBuiltinDialectTranslation(registry);
    registerLLVMDialectTranslation(registry);
    rt.context = std::make_unique<MLIRContext>(registry, MLIRContext::Threading::DISABLED);
    rt.context->loadAllAvailableDialects();
  }
  return *rt.context;
}

/// The errors `context` reports while this lives, as one line.
struct CollectErrors {
  std::string text;
  ScopedDiagnosticHandler handler;
  explicit CollectErrors(MLIRContext *context)
      : handler(context, [this](Diagnostic &diagnostic) {
          if (diagnostic.getSeverity() == DiagnosticSeverity::Error)
            text += (text.empty() ? "" : "; ") + diagnostic.str();
          return success();
        }) {}
};

void dump(Runtime &rt, ModuleOp module, int64_t M, int64_t N, int64_t K, const char *stage) {
  if (rt.dumpDir.empty())
    return;
  std::string path = rt.dumpDir + "/" + std::to_string(M) + "x" + std::to_string(N) + "x" + std::to_string(K) +
                     "." + stage + ".mlir";
  std::error_code error;
  llvm::raw_fd_ostream out(path, error);
  if (!error)
    module->print(out);
}

/// The template whose bytes are at `bytes`, parsed once, or null with the reason.
ModuleOp templateOf(Runtime &rt, const char *bytes, int64_t size, std::string &why) {
  if (!bytes || size <= 0) {
    why = "no template";
    return nullptr;
  }
  const auto key = std::make_pair(static_cast<const void *>(bytes), size);
  auto found = rt.templates.find(key);
  if (found != rt.templates.end())
    return *found->second;
  MLIRContext &context = contextOf(rt);
  CollectErrors errors(&context);
  OwningOpRef<ModuleOp> parsed = parseSourceString<ModuleOp>(llvm::StringRef(bytes, size_t(size)), &context);
  if (!parsed) {
    why = "the template does not parse: " + errors.text;
    return nullptr;
  }
  if (failed(mlir::systolic::readDynamicGemmJitOptions(*parsed, why)))
    return nullptr;
  ModuleOp result = *parsed;
  rt.templates.emplace(key, std::move(parsed));
  return result;
}

/// Steps 1 to 3 of systolic_orcjit.h for one shape.
std::unique_ptr<Shape> compile(Runtime &rt, ModuleOp templ, int64_t M, int64_t N, int64_t K) {
  auto shape = std::make_unique<Shape>();
  MLIRContext *context = templ.getContext();
  CollectErrors errors(context);
  auto refuse = [&](const std::string &why) {
    shape->error = why + (errors.text.empty() ? std::string() : ": " + errors.text);
    shape->kernel = nullptr;
    shape->engine.reset();
    return std::move(shape);
  };
  const std::array<int64_t, 3> extents{M, N, K};

  // 1, 2: the extents as constants, then the static lowering's plan and tiles.
  const Clock::time_point specializing = Clock::now();
  OwningOpRef<ModuleOp> module(templ.clone());
  std::string why;
  if (failed(mlir::systolic::materializeDynamicGemmExtents(*module, extents, why)))
    return refuse("the extents: " + why);
  bool hardError = false;
  if (failed(mlir::systolic::specializeDynamicGemm(*module, extents, shape->plan, why, hardError)))
    return refuse(hardError ? std::string("the plan failed") : "the specialization: " + why);
  shape->specializeNs = nanosSince(specializing);
  dump(rt, *module, M, N, K, "specialized");

  // 3: the FPGA runtime's calls, then the LLVM dialect.
  const Clock::time_point lowering = Clock::now();
  {
    PassManager pm(context);
    pm.addPass(mlir::systolic::createTileMatmulForFpgaPass());
    if (failed(pm.run(*module)))
      return refuse("--lower-systolic-matmul-tile-to-fpga failed");
  }
  // The FPGA lowering calls the runtime with llvm.call (TileMatmulForFpga.cpp); any call of an
  // fpga_* symbol counts.
  module->walk([&](CallOpInterface call) {
    if (auto callee = dyn_cast_if_present<SymbolRefAttr>(call.getCallableForCallee()))
      if (callee.getRootReference().getValue().starts_with("fpga_"))
        ++shape->runtimeCalls;
  });
  {
    PassManager pm(context);
    mlir::systolic::buildSystolicRuntimeToLLVMPipeline(pm);
    if (failed(pm.run(*module)))
      return refuse("--systolic-runtime-to-llvm failed");
  }
  shape->lowerNs = nanosSince(lowering);

  // What the compiled code calls: the FPGA runtime the program is linked with, the C
  // library, and memrefCopy. Each must be found now, by name, in the process.
  std::vector<std::pair<std::string, void *>> symbols;
  std::string missing;
  module->walk([&](LLVM::LLVMFuncOp function) {
    if (!function.isExternal())
      return;
    const std::string name = function.getName().str();
    void *address = name == "memrefCopy" ? reinterpret_cast<void *>(&memrefCopy) : dlsym(RTLD_DEFAULT, name.c_str());
    if (address)
      symbols.emplace_back(name, address);
    else
      missing += (missing.empty() ? "" : ", ") + name;
  });
  if (!missing.empty())
    return refuse("the program exports no " + missing +
                  " (link it with -rdynamic and with an FPGA runtime: runtime/offload/soft_runtime.c, or "
                  "runtime/fpga_matmul_tiled.cpp for the board)");

  // The JIT, as tools/systolic-matmul sets it up: the compiled function is one straight line of
  // runtime calls, compiled without optimization, the code generator's level set on the
  // target machine itself (ExecutionEngine applies jitCodeGenOptLevel to a builder it then
  // does not use: mlir/lib/ExecutionEngine/ExecutionEngine.cpp, compileFunctionCreator).
  const Clock::time_point jitting = Clock::now();
  auto builder = llvm::orc::JITTargetMachineBuilder::detectHost();
  if (!builder)
    return refuse("no JIT target: " + llvm::toString(builder.takeError()));
  builder->setCodeGenOptLevel(llvm::CodeGenOptLevel::None);
  auto targetMachine = builder->createTargetMachine();
  if (!targetMachine)
    return refuse("no JIT target: " + llvm::toString(targetMachine.takeError()));
  auto optimize = makeOptimizingTransformer(/*optLevel=*/0, /*sizeLevel=*/0, /*targetMachine=*/nullptr);
  ExecutionEngineOptions options;
  options.transformer = optimize;
  options.jitCodeGenOptLevel = llvm::CodeGenOptLevel::None;
  auto engine = ExecutionEngine::create(*module, options, std::move(*targetMachine));
  if (!engine)
    return refuse("JIT compilation failed: " + llvm::toString(engine.takeError()));
  (*engine)->registerSymbols([&](llvm::orc::MangleAndInterner interner) {
    llvm::orc::SymbolMap map;
    for (const auto &[name, address] : symbols)
      map[interner(name)] = {llvm::orc::ExecutorAddr::fromPtr(address), llvm::JITSymbolFlags::Exported};
    return map;
  });
  (*engine)->initialize();
  auto function = (*engine)->lookup(std::string("_mlir_ciface_") + mlir::systolic::kDynamicGemmJitKernel);
  if (!function)
    return refuse("JIT lookup failed: " + llvm::toString(function.takeError()));
  shape->jitNs = nanosSince(jitting);
  shape->kernel = reinterpret_cast<KernelFn>(*function);
  shape->engine = std::move(*engine);
  return shape;
}

/// The compiled function is one straight line of runtime calls, and unoptimized code
/// generation gives every value its own stack slot: tools/systolic-matmul measured its frame
/// growing by a few hundred bytes per invocation (systolic-matmul.cpp, runOnOwnStack). It runs
/// on a thread whose stack is sized as there: 16 MB, and 1 KB per runtime call.
struct KernelCall {
  KernelFn kernel;
  systolic_orcjit_memref_f32_2d *a, *b, *c;
  int64_t m, n, k;
};

/// False where no thread could be started: then the compiled function has not run and has
/// written nothing. Once a thread has started, the function runs and C is written; a thread
/// that cannot be joined then leaves C in a state the caller cannot know, and the program
/// must not go on to run the nest as written over it: the process stops.
bool runOnOwnStack(KernelCall call, uint64_t runtimeCalls) {
  pthread_attr_t attr;
  if (pthread_attr_init(&attr) != 0)
    return false;
  const size_t stackBytes = (size_t{16} << 20) + size_t(runtimeCalls) * 1024;
  pthread_t thread;
  const bool started = pthread_attr_setstacksize(&attr, stackBytes) == 0 &&
                       pthread_create(
                           &thread, &attr,
                           [](void *argument) -> void * {
                             auto *c = static_cast<KernelCall *>(argument);
                             c->kernel(c->a, c->b, c->c, c->m, c->n, c->k);
                             return nullptr;
                           },
                           &call) == 0;
  pthread_attr_destroy(&attr);
  if (!started)
    return false;
  if (pthread_join(thread, nullptr) != 0) {
    std::fprintf(stderr, "systolic-orcjit: the thread of a compiled GEMM could not be joined; C is in an "
                         "unknown state\n");
    std::abort();
  }
  return true;
}

void describe(const Shape &shape, bool hit, systolic_orcjit_call_t &out) {
  out.hit = hit ? 1 : 0;
  if (!hit) {
    out.specialize_ns = shape.specializeNs;
    out.lower_ns = shape.lowerNs;
    out.jit_ns = shape.jitNs;
    out.compile_ns = shape.specializeNs + shape.lowerNs + shape.jitNs;
  }
  out.regions = shape.plan.regions;
  out.makespan = shape.plan.makespan;
  out.blocks = shape.plan.blocks;
  out.runtime_calls = shape.runtimeCalls;
  out.devices = 0;
  for (const auto &[device, tiles] : shape.plan.tilesPerDevice) {
    if (out.devices == SYSTOLIC_ORCJIT_MAX_DEVICES)
      break;
    std::snprintf(out.device[out.devices], sizeof out.device[0], "%s", device.c_str());
    out.tiles[out.devices] = tiles;
    ++out.devices;
  }
  std::snprintf(out.error, sizeof out.error, "%s", shape.error.c_str());
}

void say(const Shape &shape, int64_t M, int64_t N, int64_t K) {
  if (!shape.kernel) {
    std::fprintf(stderr, "systolic-orcjit: %lldx%lldx%lld: not compiled: %s\n", (long long)M, (long long)N,
                 (long long)K, shape.error.c_str());
    return;
  }
  std::fprintf(stderr,
               "systolic-orcjit: %lldx%lldx%lld: compiled in %.3f s (specialize %.3f s, lower %.3f s, JIT %.3f s): "
               "%zu tile(s), %llu runtime call(s), makespan %lld cycles;",
               (long long)M, (long long)N, (long long)K,
               double(shape.specializeNs + shape.lowerNs + shape.jitNs) * 1e-9, double(shape.specializeNs) * 1e-9,
               double(shape.lowerNs) * 1e-9, double(shape.jitNs) * 1e-9, shape.plan.regions,
               (unsigned long long)shape.runtimeCalls, (long long)shape.plan.makespan);
  for (const auto &[device, tiles] : shape.plan.tilesPerDevice)
    std::fprintf(stderr, " @%s %zu", device.c_str(), tiles);
  std::fprintf(stderr, "\n");
}

} // namespace

extern "C" int32_t _mlir_ciface_systolic_orcjit_hetero_gemm(systolic_orcjit_memref_f32_2d *A,
                                                             systolic_orcjit_memref_f32_2d *B,
                                                             systolic_orcjit_memref_f32_2d *C, int64_t M,
                                                             int64_t N, int64_t K,
                                                             systolic_orcjit_memref_i8_1d *templ) {
  Runtime &rt = runtime();
  Shape *shape = nullptr;
  {
    std::lock_guard<std::mutex> lock(rt.mutex);
    ++rt.stats.calls;
    rt.last = systolic_orcjit_call_t{};
    rt.last.M = M;
    rt.last.N = N;
    rt.last.K = K;
    const char *bytes = templ ? reinterpret_cast<const char *>(templ->aligned + templ->offset) : nullptr;
    const int64_t size = templ ? templ->sizes[0] : 0;
    const auto key = std::make_tuple(static_cast<const void *>(bytes), size, M, N, K);
    auto found = rt.shapes.find(key);
    const bool hit = found != rt.shapes.end();
    if (hit) {
      ++rt.stats.hits;
      shape = found->second.get();
    } else {
      ++rt.stats.misses;
      std::string why;
      ModuleOp parsed = templateOf(rt, bytes, size, why);
      std::unique_ptr<Shape> compiled;
      if (parsed) {
        compiled = compile(rt, parsed, M, N, K);
      } else {
        compiled = std::make_unique<Shape>();
        compiled->error = why;
      }
      shape = compiled.get();
      rt.shapes.emplace(key, std::move(compiled));
      rt.stats.shapes = rt.shapes.size();
      rt.stats.compile_ns += shape->specializeNs + shape->lowerNs + shape->jitNs;
      if (rt.verbose)
        say(*shape, M, N, K);
    }
    describe(*shape, hit, rt.last);
    if (!shape->kernel) {
      ++rt.stats.refusals;
      return 1;
    }
  }
  const Clock::time_point running = Clock::now();
  const bool ran = runOnOwnStack(KernelCall{shape->kernel, A, B, C, M, N, K}, shape->runtimeCalls);
  const uint64_t runNs = nanosSince(running);
  std::lock_guard<std::mutex> lock(rt.mutex);
  rt.last.run_ns = runNs;
  rt.last.ran = ran ? 1 : 0;
  rt.stats.run_ns += runNs;
  if (!ran) {
    // Nothing ran and nothing was written (runOnOwnStack): the nest as written is safe.
    ++rt.stats.refusals;
    std::snprintf(rt.last.error, sizeof rt.last.error, "%s",
                  "no thread could be started to run the compiled function on its own stack");
    return 1;
  }
  return 0;
}

extern "C" void systolic_orcjit_last_call(systolic_orcjit_call_t *out) {
  Runtime &rt = runtime();
  std::lock_guard<std::mutex> lock(rt.mutex);
  *out = rt.last;
}

extern "C" void systolic_orcjit_stats(systolic_orcjit_stats_t *out) {
  Runtime &rt = runtime();
  std::lock_guard<std::mutex> lock(rt.mutex);
  *out = rt.stats;
}

extern "C" void systolic_orcjit_reset(void) {
  Runtime &rt = runtime();
  std::lock_guard<std::mutex> lock(rt.mutex);
  rt.shapes.clear();
  rt.templates.clear();
  rt.stats = systolic_orcjit_stats_t{};
  rt.last = systolic_orcjit_call_t{};
}
