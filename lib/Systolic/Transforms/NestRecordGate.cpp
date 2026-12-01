//===- NestRecordGate.cpp - Records of loop nests as a gate --------------===//
//
// See NestRecordGate.h. Every check below can only refuse: a record that passes all of
// them lets the lowering run its own checks, and nothing else.
//
//===----------------------------------------------------------------------===//
#include "Systolic/NestRecordGate.h"

#include "Systolic/AffineMatmulPartitioning.h"

#include "mlir/Dialect/Affine/IR/AffineOps.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"

#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"

#include <algorithm>

using namespace mlir;
using namespace mlir::systolic;
namespace json = llvm::json;

namespace {

using Fields = NestRecordFields;

const char *const kAxisName[] = {"I", "J", "K"};

/// The research tool's name of an element type: f32, f64, or bv<width>.
std::string elementName(Type type) {
  if (auto f = dyn_cast<FloatType>(type))
    return "f" + std::to_string(f.getWidth());
  if (auto i = dyn_cast<IntegerType>(type))
    return "bv" + std::to_string(i.getWidth());
  return "?";
}

/// The research tool's names of the fast-math flags, in its order.
std::vector<std::string> flagNames(arith::FastMathFlags flags) {
  static const std::pair<arith::FastMathFlags, const char *> names[] = {
      {arith::FastMathFlags::reassoc, "reassoc"}, {arith::FastMathFlags::nnan, "nnan"},
      {arith::FastMathFlags::ninf, "ninf"},       {arith::FastMathFlags::nsz, "nsz"},
      {arith::FastMathFlags::arcp, "arcp"},       {arith::FastMathFlags::contract, "contract"},
      {arith::FastMathFlags::afn, "afn"}};
  std::vector<std::string> out;
  for (const auto &[bit, name] : names)
    if (arith::bitEnumContainsAll(flags, bit))
      out.push_back(name);
  return out;
}

std::vector<std::string> namesOf(const json::Array &array, bool &wellFormed) {
  std::vector<std::string> out;
  for (const json::Value &value : array) {
    std::optional<StringRef> name = value.getAsString();
    if (!name) {
      wellFormed = false;
      return out;
    }
    out.push_back(name->str());
  }
  return out;
}

std::string joined(const std::vector<std::string> &names) {
  return names.empty() ? std::string("none") : llvm::join(names, ", ");
}

} // namespace

namespace mlir::systolic {

NestRecordDecision checkNestRecord(const NestRecordFile &file, const BoundNests &bound,
                                   const LogicalMatmul &matmul, unsigned indexWidth) {
  NestRecordDecision out;
  RecordAtNest at = checkRecordAtNest(file, bound, matmul.anchor, indexWidth, /*unmappedViews=*/false);
  if (!at.usable) {
    out.why = at.why;
    return out;
  }
  std::string &why = out.why;
  Fields fields{why};
  // The record is located and checked by itself; every reason below names the nest.
  std::string prefix = at.where + ": ";
  auto refuse = [&](const llvm::Twine &text) {
    out.agrees = false;
    if (why.empty()) {
      why = text.str();
      if (why.empty())
        why = "the record is incomplete";
    }
    why = prefix + why;
    return out;
  };
  Operation *anchor = matmul.anchor;
  const std::string &where = at.where;
  const BoundNests::Nest *nest = at.nest;
  const FunctionRoots *roots = at.roots;
  const json::Object *record = at.record;
  const json::Object *gemm = at.gemm;
  const std::string &holdsFor = at.holdsFor;
  // ---------------------------------------------------------------------------------
  // What the production recognizer found, in the same terms.
  // ---------------------------------------------------------------------------------
  std::string denseWhy;
  FailureOr<DenseLogicalGemm> dense = getDenseLogicalGemm(matmul, &denseWhy);
  if (failed(dense))
    return refuse("the lowering has no dense form of the GEMM to compare the record with: " + denseWhy);
  if (dense->numBatchDims || !matmul.demotedLoops.empty() || !matmul.reductionBatchLoops.empty())
    return refuse("the GEMM has batch loops, and a record of one box describes none");
  if (!matmul.accumulates)
    return refuse("the GEMM is an assignment C = A * B, and a record describes an accumulation");
  // The loops from the GEMM's outermost loop down to its store, outermost first.
  SmallVector<affine::AffineForOp, 3> band;
  for (Operation *op = matmul.outputStore->getParentOp();; op = op->getParentOp()) {
    if (!op)
      return refuse("the GEMM's store is not inside its outermost loop");
    auto loop = dyn_cast<affine::AffineForOp>(op);
    if (!loop)
      return refuse("the GEMM's store is under an operation (" + op->getName().getStringRef() +
                    ") that is no loop of the GEMM");
    band.push_back(loop);
    if (op == anchor)
      break;
  }
  std::reverse(band.begin(), band.end());
  if (band.size() != 3)
    return refuse("the GEMM's nest has " + std::to_string(band.size()) + " loops, and a record of one box has 3");
  for (affine::AffineForOp loop : band)
    if (!loop.hasConstantLowerBound() || !loop.hasConstantUpperBound() || loop.getStepAsInt() != 1)
      return refuse("a loop of the GEMM has no constant bounds or a step other than 1");
  // y = T x + c: each of I, J and K is one loop's counter as it is.
  const AffineLogicalMapping &mapping = matmul.logicalMapping;
  if (mapping.transformation.size() != 3 || mapping.offset.size() != 3)
    return refuse("the GEMM's logical mapping is not one row per coordinate I, J and K");
  for (unsigned axis = 0; axis < 3; ++axis) {
    const auto &row = mapping.transformation[axis];
    unsigned loop = dense->sourceDim[axis];
    bool unit = row.size() == 3 && mapping.offset[axis] == 0 && loop < 3 && dense->sourceDims[axis].size() == 1;
    for (unsigned column = 0; unit && column < 3; ++column)
      unit = row[column] == (column == loop ? 1 : 0);
    if (!unit)
      return refuse(std::string("the GEMM's coordinate ") + kAxisName[axis] + " is not the counter of one of its loops");
  }

  // M, N, K and the loops of I, J and K.
  const json::Object *extents = fields.object(*gemm, "extents", "gemm");
  const json::Array *levels = fields.array(*gemm, "levels", "gemm");
  const json::Object *axes = fields.object(*gemm, "axes", "gemm");
  if (!extents || !levels || !axes)
    return refuse("");
  static const char *const extentName[] = {"M", "N", "K"};
  for (unsigned axis = 0; axis < 3; ++axis) {
    std::optional<int64_t> extent = fields.integer(*extents, extentName[axis], "gemm.extents");
    if (!extent)
      return refuse("");
    if (*extent != dense->extent[axis])
      return refuse(std::string("the record's ") + extentName[axis] + " is " + std::to_string(*extent) +
                    " and the lowering's is " + std::to_string(dense->extent[axis]));
    const json::Array *list = fields.array(*axes, kAxisName[axis], "gemm.axes");
    if (!list)
      return refuse("");
    std::optional<int64_t> level = list->size() == 1 ? (*list)[0].getAsInteger() : std::nullopt;
    if (!level || *level != (int64_t)dense->sourceDim[axis])
      return refuse(std::string("the record's coordinate ") + kAxisName[axis] + " is not on loop " +
                    std::to_string(dense->sourceDim[axis]) + ", where the lowering has it");
  }
  if (levels->size() != 3)
    return refuse("the record has " + std::to_string(levels->size()) + " levels, and the GEMM's nest 3 loops");
  for (unsigned l = 0; l < 3; ++l) {
    const json::Object *level = (*levels)[l].getAsObject();
    if (!level)
      return refuse("the record is incomplete: a level is no object");
    std::optional<StringRef> axis = fields.string(*level, "axis", "gemm.levels[]");
    std::optional<bool> descending = fields.boolean(*level, "descending", "gemm.levels[]");
    std::optional<int64_t> lower = fields.integer(*level, "lower", "gemm.levels[]");
    std::optional<int64_t> upper = fields.integer(*level, "upper", "gemm.levels[]");
    if (!axis || !descending || !lower || !upper)
      return refuse("");
    unsigned expected = std::find(dense->sourceDim.begin(), dense->sourceDim.end(), l) - dense->sourceDim.begin();
    if (expected >= 3 || *axis != kAxisName[expected] || *descending ||
        *lower != band[l].getConstantLowerBound() || *upper != band[l].getConstantUpperBound())
      return refuse("level " + std::to_string(l) + " of the record is not loop " + std::to_string(l) +
                    " of the GEMM: axis, direction or bounds differ");
  }

  // The operands: roots, and per dimension the loop, the scale and the constant.
  const json::Object *views = fields.object(*gemm, "views", "gemm");
  if (!views)
    return refuse("");
  struct Operand {
    const char *name;
    Value memref;
    const std::array<OperandCoordinateView, 2> &view;
    const OperandLayout &layout;
    AffineMap symbolic;
    unsigned roles[2];
  };
  const Operand operands[] = {
      {"A", matmul.lhs, matmul.viewA, matmul.layoutA, matmul.symbolicA, {kLogicalI, kLogicalK}},
      {"B", matmul.rhs, matmul.viewB, matmul.layoutB, matmul.symbolicB, {kLogicalK, kLogicalJ}},
      {"C", matmul.output, matmul.viewC, matmul.layoutC, matmul.symbolicC, {kLogicalI, kLogicalJ}}};
  unsigned rootOf[3] = {0, 0, 0};
  for (auto [index, operand] : llvm::enumerate(operands)) {
    auto found = roots->number.find(operand.memref);
    if (found == roots->number.end())
      return refuse(std::string("operand ") + operand.name + " is no root of the function");
    rootOf[index] = found->second;
    auto type = cast<MemRefType>(operand.memref.getType());
    const OperandLayout &layout = operand.layout;
    if (layout.general || layout.roleDim[0] < 0 || layout.roleDim[1] < 0 || type.getRank() != 2 ||
        layout.hasBatchTerms(0) || layout.hasBatchTerms(1) || operand.symbolic)
      return refuse(std::string("the lowering's view of ") + operand.name +
                    " is not one role per dimension of a rank-2 array with no run-time offset, which a record "
                    "compares with");
    const json::Object *view = fields.object(*views, operand.name, "gemm.views");
    const json::Object *root = view ? fields.object(*view, "root", std::string("gemm.views.") + operand.name) : nullptr;
    std::optional<int64_t> rootNumber =
        root ? fields.integer(*root, "root", std::string("gemm.views.") + operand.name + ".root") : std::nullopt;
    std::optional<bool> proved =
        view ? fields.boolean(*view, "proved", std::string("gemm.views.") + operand.name) : std::nullopt;
    const json::Array *dimensions =
        view ? fields.array(*view, "dimensions", std::string("gemm.views.") + operand.name) : nullptr;
    if (!rootNumber || !proved || !dimensions)
      return refuse("");
    if (*rootNumber != (int64_t)rootOf[index])
      return refuse(std::string("the record's ") + operand.name + " is root " + std::to_string(*rootNumber) +
                    " and the lowering's is root " + std::to_string(rootOf[index]));
    if (!*proved)
      return refuse(std::string("the record does not prove the view of ") + operand.name);
    if (dimensions->size() != 2)
      return refuse(std::string("the record's view of ") + operand.name + " has " +
                    std::to_string(dimensions->size()) + " dimensions");
    for (unsigned d = 0; d < 2; ++d) {
      unsigned role = layout.roleDim[0] == (int)d ? 0 : 1;
      if (layout.roleDim[role] != (int)d)
        return refuse(std::string("the lowering reads no role in dimension ") + std::to_string(d) + " of " +
                      operand.name);
      const json::Object *dimension = (*dimensions)[d].getAsObject();
      if (!dimension)
        return refuse("the record is incomplete: a dimension of a view is no object");
      std::string at = std::string("gemm.views.") + operand.name + ".dimensions[]";
      std::optional<bool> affine = fields.boolean(*dimension, "affine", at);
      std::optional<int64_t> constant = fields.integer(*dimension, "constant", at);
      const json::Array *terms = fields.array(*dimension, "levels", at);
      const json::Array *parameters = fields.array(*dimension, "parameters", at);
      if (!affine || !constant || !terms || !parameters)
        return refuse("");
      const json::Object *term = terms->size() == 1 ? (*terms)[0].getAsObject() : nullptr;
      std::optional<int64_t> level = term ? term->getInteger("level") : std::nullopt;
      std::optional<int64_t> coefficient = term ? term->getInteger("coefficient") : std::nullopt;
      const OperandCoordinateView &mine = operand.view[role];
      if (!*affine || !parameters->empty() || !level || !coefficient ||
          *level != (int64_t)dense->sourceDim[operand.roles[role]] || *coefficient != mine.scale ||
          *constant != mine.offset)
        return refuse(std::string("dimension ") + std::to_string(d) + " of the record's view of " + operand.name +
                      " is not the lowering's: " + std::to_string(mine.scale) + " * loop " +
                      std::to_string(dense->sourceDim[operand.roles[role]]) + " + " + std::to_string(mine.offset));
    }
  }

  // The element type and the update, with the flags of both operations.
  auto store = cast<affine::AffineStoreOp>(matmul.outputStore);
  auto add = store.getValue().getDefiningOp<arith::AddFOp>();
  arith::MulFOp mul;
  bool accumulatorFirst = false;
  if (add) {
    mul = add.getRhs().getDefiningOp<arith::MulFOp>();
    accumulatorFirst = (bool)mul;
    if (!mul)
      mul = add.getLhs().getDefiningOp<arith::MulFOp>();
  }
  if (!add || !mul)
    return refuse("the GEMM's update is not one arith.addf of an arith.mulf");
  const json::Object *accumulation = fields.object(*gemm, "accumulation", "gemm");
  if (!accumulation)
    return refuse("");
  std::optional<StringRef> element = fields.string(*accumulation, "element", "gemm.accumulation");
  std::optional<StringRef> reduction = fields.string(*accumulation, "reduction", "gemm.accumulation");
  std::optional<StringRef> multiply = fields.string(*accumulation, "multiply", "gemm.accumulation");
  std::optional<bool> first = fields.boolean(*accumulation, "accumulator_first", "gemm.accumulation");
  std::optional<int64_t> sites = fields.integer(*accumulation, "sites", "gemm.accumulation");
  std::optional<bool> sitesAgree = fields.boolean(*accumulation, "sites_agree", "gemm.accumulation");
  const json::Array *reductionFlags = fields.array(*gemm, "reduction_flags", "gemm");
  const json::Array *multiplyFlags = fields.array(*gemm, "multiply_flags", "gemm");
  if (!element || !reduction || !multiply || !first || !sites || !sitesAgree || !reductionFlags || !multiplyFlags)
    return refuse("");
  std::string myElement = elementName(cast<MemRefType>(matmul.output.getType()).getElementType());
  if (*element != myElement)
    return refuse("the record's element type is " + *element + " and the GEMM's is " + myElement);
  if (*reduction != "fadd" || *multiply != "fmul" || *sites != 1 || !*sitesAgree)
    return refuse("the record's update is not one site of fadd over fmul");
  if (*first != accumulatorFirst)
    return refuse(std::string("the record's addition takes the accumulator ") + (*first ? "first" : "second") +
                  " and the GEMM's takes it " + (accumulatorFirst ? "first" : "second"));
  bool wellFormed = true;
  std::vector<std::string> recordReduction = namesOf(*reductionFlags, wellFormed);
  std::vector<std::string> recordMultiply = namesOf(*multiplyFlags, wellFormed);
  if (!wellFormed)
    return refuse("the record is incomplete: a flag is no string");
  std::vector<std::string> myReduction = flagNames(add.getFastmath());
  std::vector<std::string> myMultiply = flagNames(mul.getFastmath());
  if (recordReduction != myReduction || recordMultiply != myMultiply)
    return refuse("the record's flags (addition: " + joined(recordReduction) + "; multiplication: " +
                  joined(recordMultiply) + ") are not the GEMM's (" + joined(myReduction) + "; " +
                  joined(myMultiply) + ")");
  bool reassoc = llvm::is_contained(myReduction, "reassoc");
  if (reassoc != matmul.reductionMayReassociate)
    return refuse("the lowering reads the addition's reassoc flag otherwise");
  const json::Object *reassociation = fields.object(*record, "reassociation", "nest");
  if (!reassociation)
    return refuse("");
  std::optional<bool> sourceFlag = reassociation->getBoolean("source_flag_reassoc");
  if (!sourceFlag || *sourceFlag != reassoc)
    return refuse("the record's `reassociation.source_flag_reassoc` is not the GEMM's flag");

  // The separations the record rests on: the pairs the alias gate checks, or proofs.
  const json::Array *separations = fields.array(*record, "separation", "nest");
  if (!separations)
    return refuse("");
  std::vector<std::string> assumed;
  for (const json::Value &value : *separations) {
    const json::Object *separation = value.getAsObject();
    if (!separation)
      return refuse("the record is incomplete: a separation is no object");
    std::optional<bool> used = fields.boolean(*separation, "used", "separation[]");
    std::optional<StringRef> kind = fields.string(*separation, "kind", "separation[]");
    const json::Array *pair = fields.array(*separation, "roots", "separation[]");
    if (!used || !kind || !pair)
      return refuse("");
    std::optional<int64_t> a = pair->size() == 2 ? (*pair)[0].getAsInteger() : std::nullopt;
    std::optional<int64_t> b = pair->size() == 2 ? (*pair)[1].getAsInteger() : std::nullopt;
    if (!a || !b || *a < 0 || *b < 0 || *a >= (int64_t)roots->roots.size() || *b >= (int64_t)roots->roots.size())
      return refuse("the record is incomplete: a separation names no two roots of the function");
    if (!*used)
      continue;
    auto is = [&](unsigned x, unsigned y) {
      return (*a == (int64_t)x && *b == (int64_t)y) || (*a == (int64_t)y && *b == (int64_t)x);
    };
    if (*kind == "proof") {
      if (roots->roots[*a].argument && roots->roots[*b].argument)
        return refuse("the record proves two roots apart by an allocation, and both are arguments here");
      continue;
    }
    if (*kind != "assumption")
      return refuse("the record rests on a separation it does not know (" + *kind + ")");
    if (!is(rootOf[0], rootOf[2]) && !is(rootOf[1], rootOf[2]))
      return refuse("the record assumes roots " + std::to_string(*a) + " and " + std::to_string(*b) +
                    " apart, and the lowering checks only A and B against C");
    assumed.push_back("(" + std::to_string(*a) + ", " + std::to_string(*b) + ")");
  }

  out.agrees = true;
  out.summary = where + " (binding " + nest->binding->sha256.substr(0, 12) + ", index width " +
                std::to_string(indexWidth) + "): VERIFIED for " + holdsFor + "; " +
                std::to_string(dense->extent[0]) + "x" + std::to_string(dense->extent[1]) + "x" +
                std::to_string(dense->extent[2]) +
                ", the loops of I, J and K, the roots and views of A, B and C, the element type, the update and "
                "its flags agree; separations assumed: " +
                (assumed.empty() ? std::string("none") : llvm::join(assumed, ", ")) +
                ", which the lowering's alias gate checks itself";
  return out;
}

} // namespace mlir::systolic
