//===- DynamicExtentLowering.cpp - A record whose extents are symbols -----------===//
//
// See Systolic/DynamicExtentLowering.h.
//
//===----------------------------------------------------------------------===//

#include "Systolic/DynamicExtentLowering.h"

#include "mlir/Dialect/Affine/IR/AffineOps.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/Dialect/Utils/StaticValueUtils.h"

#include "llvm/Support/CheckedArithmetic.h"
#include "llvm/Support/JSON.h"

#include <map>
#include <set>
#include <tuple>

using namespace mlir;
using namespace mlir::systolic;
namespace json = llvm::json;

namespace {

/// A parameter as a record names it: an argument (false, n, 0) or an extent (true, root, d).
using Symbol = std::tuple<bool, unsigned, unsigned>;

std::string symbolText(const Symbol &symbol) {
  return std::get<0>(symbol) ? "extent " + std::to_string(std::get<2>(symbol)) + " of root " +
                                   std::to_string(std::get<1>(symbol))
                             : "argument " + std::to_string(std::get<1>(symbol)) + " of the function";
}

/// A parameter of a JSON object with `source` and `argument`, or `root` and `dimension`.
std::optional<Symbol> symbolOf(const json::Object &object) {
  std::optional<StringRef> source = object.getString("source");
  std::optional<int64_t> argument = object.getInteger("argument");
  std::optional<int64_t> root = object.getInteger("root");
  std::optional<int64_t> dimension = object.getInteger("dimension");
  if (source && *source == "argument" && argument && *argument >= 0)
    return Symbol{false, unsigned(*argument), 0};
  if (source && *source == "extent" && root && dimension && *root >= 0 && *dimension >= 0)
    return Symbol{true, unsigned(*root), unsigned(*dimension)};
  return std::nullopt;
}

/// One loop of the nest: its counter and where it stops.
struct Loop {
  Operation *op = nullptr;
  Value counter;
  Value upper; // Without one: constantUpper.
  int64_t constantUpper = 0;
};

/// Reads `op` as a loop from 0 by 1 that carries nothing; the reason in `why` otherwise.
bool readLoop(Operation *op, Loop &out, std::string &why) {
  out.op = op;
  if (op->getNumResults() != 0) {
    why = "a loop of the nest carries values from one iteration to the next";
    return false;
  }
  if (auto loop = dyn_cast<scf::ForOp>(op)) {
    if (getConstantIntValue(loop.getLowerBound()) != std::optional<int64_t>(0) ||
        getConstantIntValue(loop.getStep()) != std::optional<int64_t>(1)) {
      why = "a loop of the nest does not run from the constant 0 by 1";
      return false;
    }
    out.counter = loop.getInductionVar();
    if (std::optional<int64_t> upper = getConstantIntValue(loop.getUpperBound()))
      out.constantUpper = *upper;
    else
      out.upper = loop.getUpperBound();
    return true;
  }
  if (auto loop = dyn_cast<affine::AffineForOp>(op)) {
    if (!loop.hasConstantLowerBound() || loop.getConstantLowerBound() != 0 || loop.getStepAsInt() != 1) {
      why = "a loop of the nest does not run from the constant 0 by 1";
      return false;
    }
    out.counter = loop.getInductionVar();
    if (loop.hasConstantUpperBound()) {
      out.constantUpper = loop.getConstantUpperBound();
      return true;
    }
    AffineMap map = loop.getUpperBoundMap();
    auto operands = loop.getUpperBoundOperands();
    if (map.getNumResults() == 1) {
      AffineExpr result = map.getResult(0);
      if (auto dim = dyn_cast<AffineDimExpr>(result))
        out.upper = operands[dim.getPosition()];
      else if (auto symbol = dyn_cast<AffineSymbolExpr>(result))
        out.upper = operands[map.getNumDims() + symbol.getPosition()];
    }
    if (!out.upper) {
      why = "the upper bound of a loop of the nest is neither a constant nor one value";
      return false;
    }
    return true;
  }
  why = std::string("a loop of the nest is ") + op->getName().getStringRef().str() +
        ", and a nest whose extents are symbols is read of scf.for and affine.for";
  return false;
}

/// A load or a store: its memref and, per dimension, the value its subscript is.
struct Access {
  Value memref;
  SmallVector<Value, 2> indices;
};

std::optional<Access> accessOf(Operation *op) {
  Access out;
  if (auto load = dyn_cast<memref::LoadOp>(op)) {
    out.memref = load.getMemRef();
    out.indices.assign(load.getIndices().begin(), load.getIndices().end());
    return out;
  }
  if (auto store = dyn_cast<memref::StoreOp>(op)) {
    out.memref = store.getMemRef();
    out.indices.assign(store.getIndices().begin(), store.getIndices().end());
    return out;
  }
  AffineMap map;
  SmallVector<Value, 4> operands;
  if (auto load = dyn_cast<affine::AffineLoadOp>(op)) {
    out.memref = load.getMemRef();
    map = load.getAffineMap();
    operands.assign(load.getMapOperands().begin(), load.getMapOperands().end());
  } else if (auto store = dyn_cast<affine::AffineStoreOp>(op)) {
    out.memref = store.getMemRef();
    map = store.getAffineMap();
    operands.assign(store.getMapOperands().begin(), store.getMapOperands().end());
  } else {
    return std::nullopt;
  }
  for (AffineExpr result : map.getResults()) {
    if (auto dim = dyn_cast<AffineDimExpr>(result))
      out.indices.push_back(operands[dim.getPosition()]);
    else if (auto symbol = dyn_cast<AffineSymbolExpr>(result))
      out.indices.push_back(operands[map.getNumDims() + symbol.getPosition()]);
    else
      return std::nullopt;
  }
  return out;
}

} // namespace

FailureOr<DynamicExtentNest> mlir::systolic::analyzeDynamicExtentNest(const NestRecordFile &file,
                                                                       const BoundNests &bound,
                                                                       Operation *anchor, unsigned indexWidth,
                                                                       bool &applies, std::string &why) {
  applies = false;
  RecordAtNest at = checkRecordAtNest(file, bound, anchor, indexWidth, /*unmappedViews=*/true);
  if (!at.usable || !at.dynamicExtents)
    return failure(); // The caller's reading says why.
  applies = true;
  auto refuse = [&](const llvm::Twine &text) -> FailureOr<DynamicExtentNest> {
    if (why.empty())
      why = text.str();
    if (why.empty())
      why = "the record is incomplete";
    why = at.where + ": " + why;
    return failure();
  };
  NestRecordFields fields{why};
  const json::Object &gemm = *at.gemm;
  const json::Object &record = *at.record;
  func::FuncOp function = at.function;
  DynamicExtentNest out;
  out.where = at.where;
  out.tiles.anchor = anchor;

  // ---------------------------------------------------------------------------------
  // The nest: three loops, each the only loop of the one around it.
  // ---------------------------------------------------------------------------------
  std::array<Loop, 3> loops;
  Operation *next = anchor;
  for (unsigned d = 0; d < 3; ++d) {
    if (!next)
      return refuse("the nest has fewer than three loops, one inside the other");
    std::string reason;
    if (!readLoop(next, loops[d], reason))
      return refuse(reason);
    if (d == 2)
      break;
    Operation *inner = nullptr;
    for (Operation &op : next->getRegion(0).front()) {
      if (op.hasTrait<OpTrait::IsTerminator>() || isa<arith::ConstantOp>(op))
        continue;
      if (!isa<scf::ForOp, affine::AffineForOp>(op) || inner)
        return refuse(std::string("between two loops the nest holds ") + op.getName().getStringRef().str() +
                      ", and a nest whose extents are symbols is read as three loops around one update");
      inner = &op;
    }
    next = inner;
  }
  if (isa<affine::AffineForOp>(anchor) && !isa<func::FuncOp>(anchor->getParentOp()))
    return refuse("the affine.for nest is not in the top-level block of its function, where the bounds of its "
                  "copies are symbols");

  // ---------------------------------------------------------------------------------
  // The update: one multiply-accumulate in f32, the record's.
  // ---------------------------------------------------------------------------------
  SmallVector<Operation *, 3> loads;
  Operation *storeOp = nullptr;
  arith::AddFOp add;
  arith::MulFOp mul;
  for (Operation &op : loops[2].op->getRegion(0).front()) {
    if (op.hasTrait<OpTrait::IsTerminator>())
      continue;
    if (isa<memref::LoadOp, affine::AffineLoadOp>(op))
      loads.push_back(&op);
    else if (isa<memref::StoreOp, affine::AffineStoreOp>(op) && !storeOp)
      storeOp = &op;
    else if (isa<arith::AddFOp>(op) && !add)
      add = cast<arith::AddFOp>(op);
    else if (isa<arith::MulFOp>(op) && !mul)
      mul = cast<arith::MulFOp>(op);
    else
      return refuse(std::string("the loop body holds ") + op.getName().getStringRef().str() +
                    ", and a nest whose extents are symbols is read as one multiply-accumulate of three loads");
  }
  if (loads.size() != 3 || !storeOp || !add || !mul)
    return refuse("the loop body is not one multiply-accumulate of three loads, a product, a sum and a store");
  Value stored = isa<memref::StoreOp>(storeOp) ? cast<memref::StoreOp>(storeOp).getValueToStore()
                                               : cast<affine::AffineStoreOp>(storeOp).getValueToStore();
  if (stored != add.getResult())
    return refuse("the store does not write the sum");
  const bool accumulatorFirst = add.getRhs() == mul.getResult();
  if (!accumulatorFirst && add.getLhs() != mul.getResult())
    return refuse("the addition does not add the product");
  Operation *accumulatorLoad = (accumulatorFirst ? add.getLhs() : add.getRhs()).getDefiningOp();
  Operation *factor[2] = {mul.getLhs().getDefiningOp(), mul.getRhs().getDefiningOp()};
  if (!accumulatorLoad || !llvm::is_contained(loads, accumulatorLoad) || !factor[0] || !factor[1] ||
      !llvm::is_contained(loads, factor[0]) || !llvm::is_contained(loads, factor[1]) || factor[0] == factor[1] ||
      factor[0] == accumulatorLoad || factor[1] == accumulatorLoad)
    return refuse("the update is not a sum of one load and the product of the two others");
  for (Operation *op : {add.getOperation(), mul.getOperation(), accumulatorLoad, factor[0], factor[1]})
    if (!op->getResult(0).hasOneUse())
      return refuse("a value of the update has another use in the body");
  if (!add.getType().isF32() || mul.getType() != add.getType())
    return refuse("the update is not in f32, the device's binary32");
  std::optional<Access> storeAccess = accessOf(storeOp), cAccess = accessOf(accumulatorLoad);
  std::optional<Access> factorAccess[2] = {accessOf(factor[0]), accessOf(factor[1])};
  if (!storeAccess || !cAccess || !factorAccess[0] || !factorAccess[1])
    return refuse("a subscript of the update is no single value");
  if (storeAccess->memref != cAccess->memref || storeAccess->indices != cAccess->indices)
    return refuse("the accumulator is not read from the cell the sum is stored to");

  const json::Object *accumulation = fields.object(gemm, "accumulation", "gemm");
  if (!accumulation)
    return refuse("");
  std::optional<StringRef> elementName = fields.string(*accumulation, "element", "gemm.accumulation");
  std::optional<StringRef> reduction = fields.string(*accumulation, "reduction", "gemm.accumulation");
  std::optional<StringRef> multiply = fields.string(*accumulation, "multiply", "gemm.accumulation");
  std::optional<bool> first = fields.boolean(*accumulation, "accumulator_first", "gemm.accumulation");
  std::optional<int64_t> sites = fields.integer(*accumulation, "sites", "gemm.accumulation");
  std::optional<bool> sitesAgree = fields.boolean(*accumulation, "sites_agree", "gemm.accumulation");
  const json::Array *reductionFlags = fields.array(gemm, "reduction_flags", "gemm");
  const json::Array *multiplyFlags = fields.array(gemm, "multiply_flags", "gemm");
  if (!elementName || !reduction || !multiply || !first || !sites || !sitesAgree || !reductionFlags ||
      !multiplyFlags)
    return refuse("");
  if (*elementName != nestRecordElementName(add.getType()))
    return refuse("the record's element type is " + *elementName + " and the nest's is " +
                  nestRecordElementName(add.getType()));
  if (*reduction != "fadd" || *multiply != "fmul" || *sites != 1 || !*sitesAgree)
    return refuse("the record's update is not one site of fadd over fmul");
  if (*first != accumulatorFirst)
    return refuse("the record's addition takes the accumulator on the other side");
  auto namesOf = [](const json::Array &array) {
    std::vector<std::string> names;
    for (const json::Value &value : array)
      names.push_back(value.getAsString().value_or("?").str());
    return names;
  };
  if (namesOf(*reductionFlags) != nestRecordFlagNames(add.getFastmath()) ||
      namesOf(*multiplyFlags) != nestRecordFlagNames(mul.getFastmath()))
    return refuse("the record's flags are not the nest's");
  out.reassoc = arith::bitEnumContainsAll(add.getFastmath(), arith::FastMathFlags::reassoc);
  const json::Object *reassociation = fields.object(record, "reassociation", "nest");
  if (!reassociation)
    return refuse("");
  std::optional<bool> sourceFlag = reassociation->getBoolean("source_flag_reassoc");
  if (!sourceFlag || *sourceFlag != out.reassoc)
    return refuse("the record's `reassociation.source_flag_reassoc` is not the nest's flag");

  // ---------------------------------------------------------------------------------
  // The roots, and the scope: every entry a value of this function.
  // ---------------------------------------------------------------------------------
  std::vector<Value> rootValue(at.roots->roots.size());
  for (const auto &[value, number] : at.roots->number)
    if (number < rootValue.size())
      rootValue[number] = value;
  auto runValue = [&](const Symbol &symbol, RunValue &value, std::string &reason) {
    if (!std::get<0>(symbol)) {
      const unsigned n = std::get<1>(symbol);
      if (n >= function.getNumArguments() || !function.getArgument(n).getType().isIndex()) {
        reason = symbolText(symbol) + " is no index argument";
        return false;
      }
      value.value = function.getArgument(n);
      return true;
    }
    const unsigned root = std::get<1>(symbol), d = std::get<2>(symbol);
    auto type = root < rootValue.size() && rootValue[root] ? dyn_cast<MemRefType>(rootValue[root].getType())
                                                           : MemRefType();
    if (!type || d >= unsigned(type.getRank())) {
      reason = symbolText(symbol) + " is no extent of a root of the function";
      return false;
    }
    value.memref = rootValue[root];
    value.dimension = d;
    return true;
  };
  std::map<Symbol, std::pair<int64_t, int64_t>> ranges;
  const json::Array *scope = fields.array(record, "scope", "nest");
  if (!scope)
    return refuse("");
  for (const json::Value &value : *scope) {
    const json::Object *entry = value.getAsObject();
    std::optional<int64_t> lower = entry ? entry->getInteger("lower") : std::nullopt;
    std::optional<int64_t> upper = entry ? entry->getInteger("upper") : std::nullopt;
    std::optional<int64_t> argument = entry ? entry->getInteger("argument") : std::nullopt;
    std::optional<int64_t> root = entry ? entry->getInteger("root") : std::nullopt;
    std::optional<int64_t> dimension = entry ? entry->getInteger("dimension") : std::nullopt;
    if (!lower || !upper || (!argument && !(root && dimension)) || (argument && *argument < 0) ||
        (root && (*root < 0 || !dimension || *dimension < 0)))
      return refuse("the record is incomplete: an entry of `nest.scope` is no range of an argument or of an extent");
    Symbol symbol = argument ? Symbol{false, unsigned(*argument), 0} : Symbol{true, unsigned(*root), unsigned(*dimension)};
    if (*lower > *upper)
      return refuse("the range of " + symbolText(symbol) + " in the record's scope is empty");
    RunValue named;
    std::string reason;
    if (!runValue(symbol, named, reason))
      return refuse("the record's scope: " + reason);
    auto [known, fresh] = ranges.emplace(symbol, std::make_pair(*lower, *upper));
    if (!fresh) {
      known->second.first = std::max(known->second.first, *lower);
      known->second.second = std::min(known->second.second, *upper);
    }
  }

  // ---------------------------------------------------------------------------------
  // The levels: level l is the loop at depth l, and runs to what that loop runs to.
  // ---------------------------------------------------------------------------------
  const json::Array *levels = fields.array(gemm, "levels", "gemm");
  const json::Array *extents = fields.array(gemm, "parametric_extents", "gemm");
  if (!levels || !extents)
    return refuse("");
  if (levels->size() != 3)
    return refuse("the record has " + std::to_string(levels->size()) + " levels, and the nest three loops");
  std::array<int, 3> axisOfLevel{-1, -1, -1};
  std::array<bool, 3> axisSeen{false, false, false};
  const char *extentName[3] = {"M", "N", "K"};
  std::array<std::string, 3> extentText;
  std::set<Symbol> dynamicSymbols; // What a level runs to: any value from 1 at run time.
  for (unsigned l = 0; l < 3; ++l) {
    const json::Object *level = (*levels)[l].getAsObject();
    std::optional<int64_t> number = level ? level->getInteger("level") : std::nullopt;
    std::optional<StringRef> axis = level ? level->getString("axis") : std::nullopt;
    std::optional<bool> descending = level ? level->getBoolean("descending") : std::nullopt;
    std::optional<int64_t> lower = level ? level->getInteger("lower") : std::nullopt;
    std::optional<int64_t> stride = level ? level->getInteger("stride") : std::nullopt;
    const int a = axis && axis->size() == 1 ? int(StringRef("IJK").find(*axis)) : -1;
    if (!number || *number != int64_t(l) || a < 0 || a > 2 || axisSeen[a] || !descending || *descending || !lower ||
        *lower != 0 || (stride && *stride != 1))
      return refuse("level " + std::to_string(l) + " of the record is no ascending level from 0 by 1 of one of I, "
                    "J and K");
    axisSeen[a] = true;
    axisOfLevel[l] = a;
    out.tiles.depth[a] = l;
    const Loop &loop = loops[l];
    std::optional<int64_t> constant = level->getInteger("upper");
    if (!loop.upper) {
      if (!constant || *constant != loop.constantUpper)
        return refuse("loop " + std::to_string(l) + " of the nest runs to the constant " +
                      std::to_string(loop.constantUpper) + ", and level " + std::to_string(l) +
                      " of the record does not");
      if (loop.constantUpper < 1)
        return refuse("loop " + std::to_string(l) + " of the nest has no iteration");
      out.tiles.constantUpper[a] = loop.constantUpper;
      extentText[a] = std::to_string(loop.constantUpper);
      continue;
    }
    // The record's parameter of this level.
    const json::Object *parameter = nullptr;
    bool wellFormed = !constant;
    for (const json::Value &value : *extents) {
      const json::Object *extent = value.getAsObject();
      if (!extent || extent->getInteger("level") != std::optional<int64_t>(l))
        continue;
      const json::Object *lowerForm = extent->getObject("lower_form");
      const json::Object *upperForm = extent->getObject("upper_form");
      const json::Array *lowerParameters = lowerForm ? lowerForm->getArray("parameters") : nullptr;
      const json::Array *upperParameters = upperForm ? upperForm->getArray("parameters") : nullptr;
      wellFormed = wellFormed && !parameter && extent->getBoolean("affine") == std::optional<bool>(true) &&
                   extent->getBoolean("uniform_over_groups") == std::optional<bool>(true) && lowerParameters &&
                   lowerParameters->empty() && lowerForm->getInteger("constant") == std::optional<int64_t>(0) &&
                   upperParameters && upperParameters->size() == 1 &&
                   upperForm->getInteger("constant") == std::optional<int64_t>(0);
      parameter = wellFormed ? (*upperParameters)[0].getAsObject() : nullptr;
      wellFormed = wellFormed && parameter && parameter->getInteger("coefficient") == std::optional<int64_t>(1);
    }
    std::optional<Symbol> symbol = wellFormed && parameter ? symbolOf(*parameter) : std::nullopt;
    if (!symbol)
      return refuse("the upper bound of level " + std::to_string(l) + " of the record is not one argument of the "
                    "function or one extent of a root, taken once (gemm.parametric_extents)");
    // The very value the loop runs to.
    std::string nestText = "a value that is neither an argument of the function nor an extent of a root";
    bool same = false;
    if (auto argument = dyn_cast<BlockArgument>(loop.upper);
        argument && argument.getOwner() == &function.getBody().front()) {
      nestText = "argument " + std::to_string(argument.getArgNumber()) + " of the function";
      same = !std::get<0>(*symbol) && std::get<1>(*symbol) == argument.getArgNumber();
    } else if (auto dim = loop.upper.getDefiningOp<memref::DimOp>()) {
      std::optional<int64_t> index = dim.getConstantIndex();
      auto root = at.roots->number.find(dim.getSource());
      if (index && root != at.roots->number.end()) {
        nestText = "extent " + std::to_string(*index) + " of root " + std::to_string(root->second);
        same = std::get<0>(*symbol) && std::get<1>(*symbol) == root->second &&
               int64_t(std::get<2>(*symbol)) == *index;
      }
    }
    if (!same)
      return refuse("level " + std::to_string(l) + " of the record runs to " + symbolText(*symbol) + ", and loop " +
                    std::to_string(l) + " of the nest to " + nestText);
    if (!loop.upper.getType().isIndex())
      return refuse("loop " + std::to_string(l) + " of the nest does not run to a value of type index");
    if (!ranges.count(*symbol))
      return refuse("level " + std::to_string(l) + " of the record runs to " + symbolText(*symbol) +
                    ", which has no range in the record's scope");
    out.tiles.upper[a] = loop.upper;
    extentText[a] = symbolText(*symbol) + ", verified in [" + std::to_string(ranges[*symbol].first) + ", " +
                    std::to_string(ranges[*symbol].second) + "]";
    dynamicSymbols.insert(*symbol);
  }
  for (unsigned a = 0; a < 3; ++a)
    out.summary += std::string(a ? ", " : "") + extentName[a] + " " + extentText[a];

  // ---------------------------------------------------------------------------------
  // The views: the record's are the body's accesses, rows first.
  // ---------------------------------------------------------------------------------
  const json::Object *views = fields.object(gemm, "views", "gemm");
  if (!views)
    return refuse("");
  const char *viewName[3] = {"A", "B", "C"};
  const unsigned axisOf[3][2] = {{0, 2}, {2, 1}, {0, 1}};
  std::array<Access, 3> viewAccess;
  for (unsigned x = 0; x < 3; ++x) {
    const std::string name = viewName[x];
    const json::Object *view = fields.object(*views, name, "gemm.views");
    const json::Object *root = view ? fields.object(*view, "root", "gemm.views." + name) : nullptr;
    const json::Array *dimensions = view ? fields.array(*view, "dimensions", "gemm.views." + name) : nullptr;
    std::optional<int64_t> rootNumber = root ? fields.integer(*root, "root", "gemm.views." + name + ".root") : std::nullopt;
    if (!view || !root || !dimensions || !rootNumber)
      return refuse("");
    if (view->getBoolean("proved") != std::optional<bool>(true) ||
        view->getBoolean("affine") != std::optional<bool>(true))
      return refuse("the view of " + name + " has no proved affine closed form");
    if (*rootNumber < 0 || size_t(*rootNumber) >= rootValue.size() || !rootValue[*rootNumber])
      return refuse("the view of " + name + " is of no root of the function");
    Value memref = rootValue[*rootNumber];
    auto type = cast<MemRefType>(memref.getType());
    if (type.getRank() != 2 || dimensions->size() != 2 || !type.getLayout().isIdentity())
      return refuse("the view of " + name + " is not of a memref of two dimensions in the identity layout");
    viewAccess[x].memref = memref;
    for (unsigned d = 0; d < 2; ++d) {
      const json::Object *dimension = (*dimensions)[d].getAsObject();
      const json::Array *dimLevels = dimension ? dimension->getArray("levels") : nullptr;
      const json::Array *dimParameters = dimension ? dimension->getArray("parameters") : nullptr;
      const json::Object *only = dimLevels && dimLevels->size() == 1 ? (*dimLevels)[0].getAsObject() : nullptr;
      std::optional<int64_t> level = only ? only->getInteger("level") : std::nullopt;
      if (!dimension || dimension->getBoolean("affine") != std::optional<bool>(true) ||
          dimension->getInteger("constant") != std::optional<int64_t>(0) || !dimParameters ||
          !dimParameters->empty() || !only || only->getInteger("coefficient") != std::optional<int64_t>(1) ||
          !level || *level < 0 || *level > 2)
        return refuse("dimension " + std::to_string(d) + " of the view of " + name + " is not one level's value, "
                      "and a nest whose extents are symbols is lowered only where every subscript is one loop's "
                      "counter");
      if (unsigned(axisOfLevel[*level]) != axisOf[x][d])
        return refuse("dimension " + std::to_string(d) + " of the view of " + name + " reads the level of " +
                      std::string(1, "IJK"[axisOfLevel[*level]]) + ", and a nest whose extents are symbols is "
                      "lowered only as C[i][j] += A[i][k] * B[k][j], rows first");
      viewAccess[x].indices.push_back(loops[*level].counter);
      // Both constants: the extent holds the level.
      const unsigned a = axisOf[x][d];
      if (!type.isDynamicDim(d) && !out.tiles.upper[a] && out.tiles.constantUpper[a] > type.getDimSize(d))
        return refuse("dimension " + std::to_string(d) + " of the view of " + name + " reaches " +
                      std::to_string(out.tiles.constantUpper[a]) + ", and the root has " +
                      std::to_string(type.getDimSize(d)));
    }
    out.tiles.memref[x] = memref;
  }
  auto sameAccess = [](const Access &a, const Access &b) { return a.memref == b.memref && a.indices == b.indices; };
  if (!sameAccess(viewAccess[2], *cAccess))
    return refuse("the record's view of C is not the cell the nest accumulates into");
  const bool inOrder = sameAccess(viewAccess[0], *factorAccess[0]) && sameAccess(viewAccess[1], *factorAccess[1]);
  const bool swapped = sameAccess(viewAccess[0], *factorAccess[1]) && sameAccess(viewAccess[1], *factorAccess[0]);
  if (!inOrder && !swapped)
    return refuse("the record's views of A and B are not the two factors the nest multiplies");

  // ---------------------------------------------------------------------------------
  // The record's runtime guard.
  // ---------------------------------------------------------------------------------
  const json::Object *bounds = fields.object(gemm, "dynamic_bounds", "gemm");
  const json::Array *guards = bounds ? fields.array(*bounds, "runtime_guard", "gemm.dynamic_bounds") : nullptr;
  if (!guards)
    return refuse("");
  for (const json::Value &value : *guards) {
    const json::Object *guard = value.getAsObject();
    std::optional<StringRef> kind = guard ? guard->getString("kind") : std::nullopt;
    std::optional<int64_t> root = guard ? guard->getInteger("root") : std::nullopt;
    std::optional<int64_t> dimension = guard ? guard->getInteger("dimension") : std::nullopt;
    std::optional<int64_t> constant = guard ? guard->getInteger("constant") : std::nullopt;
    const json::Array *parameters = guard ? guard->getArray("parameters") : nullptr;
    if (!kind || *kind != "extent_at_least" || !root || !dimension || !constant || !parameters || *root < 0 ||
        *dimension < 0 || *constant < 0)
      return refuse("a conjunct of the record's runtime guard is not read: it is no extent_at_least of a root, a "
                    "dimension, a constant that is not negative and parameters");
    DynamicExtentTiles::Guard one;
    std::string reason;
    if (!runValue(Symbol{true, unsigned(*root), unsigned(*dimension)}, one.extent, reason))
      return refuse("the record's runtime guard: " + reason);
    one.constant = *constant;
    // The right-hand side is in 64 bits at every value of the run: nothing bounds a level's
    // upper bound from above, so it is at most one such value, taken once, and no constant.
    int64_t taken = 0;
    for (const json::Value &entry : *parameters) {
      const json::Object *parameter = entry.getAsObject();
      std::optional<int64_t> coefficient = parameter ? parameter->getInteger("coefficient") : std::nullopt;
      std::optional<Symbol> symbol = parameter ? symbolOf(*parameter) : std::nullopt;
      RunValue term;
      if (!coefficient || *coefficient < 0 || !symbol)
        return refuse("a conjunct of the record's runtime guard is not read: a parameter of it has no "
                      "coefficient that is not negative, or is neither an argument nor an extent");
      if (!runValue(*symbol, term, reason))
        return refuse("the record's runtime guard: " + reason);
      if (!dynamicSymbols.count(*symbol))
        return refuse("the record's runtime guard reads " + symbolText(*symbol) +
                      ", which no level of the record runs to");
      taken = *coefficient > 1 ? 2 : taken + *coefficient;
      one.terms.push_back({*coefficient, term});
    }
    if (taken > 1 || (taken == 1 && *constant != 0))
      return refuse("a conjunct of the record's runtime guard may overflow 64 bits at some value of the run: its "
                    "right-hand side is more than one upper bound of a level, taken once");
    out.tiles.guards.push_back(std::move(one));
  }
  return out;
}
