//===- NestRecordChecks.cpp - A record of a loop nest, by itself ----------===//
//
// See Systolic/NestRecordChecks.h. Every check below can only refuse: a record that passes
// all of them lets the lowering run its own checks, and nothing else.
//
//===----------------------------------------------------------------------===//
#include "Systolic/NestRecordChecks.h"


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

/// The research tool's refusals (NestRecord.cpp, mappingRefusals) that say only that a view
/// has no affine closed form: none was proposed, or a dimension of the one proposed is not
/// affine. Stage 3's tables read such views off the nest itself. Every other refusal about a
/// view (no root, not proved, a parameter, a coordinate that is no role) is no such refusal.
bool isUnmappedViewRefusal(StringRef text) {
  for (StringRef name : {"A", "B", "C"}) {
    if (text == ("the view of " + name + " has no proposed closed form").str())
      return true;
    StringRef rest = text;
    if (!rest.consume_front("dimension "))
      continue;
    size_t digits = 0;
    while (digits < rest.size() && llvm::isDigit(rest[digits]))
      ++digits;
    if (digits == 0)
      continue;
    rest = rest.drop_front(digits);
    if (rest.consume_front((" of the view of " + name + " is not affine: ").str()))
      return true;
  }
  return false;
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

} // namespace

namespace mlir::systolic {

bool isBatchRefusal(StringRef text) {
  if (text == "the family has a batch coordinate (axis P), and batches are not mapped")
    return true;
  // "dimension D of the view of X reads level L (axis P), which is no role of X"
  StringRef rest = text;
  if (!rest.consume_front("dimension "))
    return false;
  rest = rest.drop_while(llvm::isDigit);
  if (!rest.consume_front(" of the view of ") || rest.empty() || !StringRef("ABC").contains(rest.front()))
    return false;
  const char operand = rest.front();
  rest = rest.drop_front();
  if (!rest.consume_front(" reads level "))
    return false;
  rest = rest.drop_while(llvm::isDigit);
  return rest == (StringRef(" (axis P), which is no role of ") + StringRef(&operand, 1)).str();
}

bool isSplitAxisRefusal(StringRef text) {
  StringRef rest = text;
  if (!rest.consume_front("axis ") || rest.empty() || !StringRef("IJK").contains(rest.front()))
    return false;
  rest = rest.drop_front();
  if (!rest.consume_front(" has "))
    return false;
  StringRef digits = rest.take_while(llvm::isDigit);
  unsigned levels = 0;
  if (digits.empty() || digits.getAsInteger(10, levels) || levels < 2)
    return false;
  return rest.drop_front(digits.size()) == " levels, and a box has one";
}

int unitAxisOfRefusal(StringRef text) {
  for (int a = 0; a < 3; ++a)
    if (text == (StringRef("axis ") + StringRef(&"IJK"[a], 1) + " has 0 levels, and a box has one").str())
      return a;
  return -1;
}

FailureOr<NestRecordFile> NestRecordFile::load(StringRef path, std::string &error) {
  llvm::ErrorOr<std::unique_ptr<llvm::MemoryBuffer>> buffer = llvm::MemoryBuffer::getFile(path, /*IsText=*/true);
  if (!buffer) {
    error = "cannot read " + path.str() + ": " + buffer.getError().message();
    return failure();
  }
  llvm::Expected<json::Value> parsed = json::parse((*buffer)->getBuffer());
  if (!parsed) {
    error = path.str() + " is no JSON: " + llvm::toString(parsed.takeError());
    return failure();
  }
  NestRecordFile out;
  out.document = std::make_shared<json::Value>(std::move(*parsed));
  const json::Array *functions = out.document->getAsArray();
  if (!functions) {
    error = path.str() + " is no array of function objects";
    return failure();
  }
  for (const json::Value &value : *functions) {
    const json::Object *function = value.getAsObject();
    if (!function) {
      error = path.str() + ": an element is no function object";
      return failure();
    }
    std::optional<StringRef> schema = function->getString("schema");
    if (!schema || *schema != kNestRecordSchema) {
      error = path.str() + ": a function object is not of the format " + kNestRecordSchema +
              (schema ? " (it is " + schema->str() + ")" : std::string(" (it names none)"));
      return failure();
    }
    std::optional<StringRef> name = function->getString("function");
    if (!name) {
      error = path.str() + ": a function object names no function";
      return failure();
    }
    if (!out.functions.try_emplace(*name, function).second) {
      error = path.str() + ": two function objects for " + name->str();
      return failure();
    }
    const json::Array *nests = function->getArray("nests");
    if (!nests) {
      error = path.str() + ": function " + name->str() + " has no list of nests";
      return failure();
    }
    auto &byOrdinal = out.nests[*name];
    for (const json::Value &element : *nests) {
      const json::Object *nest = element.getAsObject();
      std::optional<int64_t> ordinal = nest ? nest->getInteger("nest") : std::nullopt;
      if (!ordinal || *ordinal < 0) {
        error = path.str() + ": a nest of " + name->str() + " has no number";
        return failure();
      }
      if (!byOrdinal.try_emplace((unsigned)*ordinal, nest).second) {
        error = path.str() + ": two records of nest " + std::to_string(*ordinal) + " of " + name->str();
        return failure();
      }
    }
  }
  return out;
}

const json::Object *NestRecordFile::function(StringRef name) const {
  auto found = functions.find(name);
  return found == functions.end() ? nullptr : found->second;
}

const json::Object *NestRecordFile::nest(StringRef function, unsigned ordinal) const {
  auto found = nests.find(function);
  if (found == nests.end())
    return nullptr;
  auto record = found->second.find(ordinal);
  return record == found->second.end() ? nullptr : record->second;
}

BoundNests::BoundNests(ModuleOp module) {
  module.walk([&](func::FuncOp function) {
    if (function.isExternal())
      return;
    FunctionRoots roots = numberFunctionRoots(function);
    for (auto [ordinal, loop] : llvm::enumerate(outermostLoops(function))) {
      Nest nest;
      nest.function = function;
      nest.ordinal = ordinal;
      std::string why;
      FailureOr<NestBinding> binding = computeNestBinding(function, loop, ordinal, roots, why);
      if (succeeded(binding))
        nest.binding = std::move(*binding);
      else
        nest.refusal = why;
      nestOf[loop] = std::move(nest);
    }
    rootsOf[function.getOperation()] = std::move(roots);
  });
}

const BoundNests::Nest *BoundNests::find(Operation *loop) const {
  auto found = nestOf.find(loop);
  return found == nestOf.end() ? nullptr : &found->second;
}

const FunctionRoots *BoundNests::roots(func::FuncOp function) const {
  auto found = rootsOf.find(function.getOperation());
  return found == rootsOf.end() ? nullptr : &found->second;
}

RecordAtNest checkRecordAtNest(const NestRecordFile &file, const BoundNests &bound, Operation *anchor,
                               unsigned indexWidth, bool unmappedViews, RecordReading reading) {
  RecordAtNest out;
  std::string &why = out.why;
  Fields fields{why};
  // The first reason is kept: a field that is missing has already said so. Once the nest
  // is located, every reason names it.
  std::string prefix;
  auto refuse = [&](const llvm::Twine &text) {
    out.usable = false;
    if (why.empty()) {
      why = text.str();
      if (why.empty())
        why = "the record is incomplete";
    }
    why = prefix + why;
    return out;
  };

  // ---------------------------------------------------------------------------------
  // Which record: the nest as it stood at the pass's input, by function and position.
  // ---------------------------------------------------------------------------------
  auto function = anchor->getParentOfType<func::FuncOp>();
  if (!function)
    return refuse("the GEMM is in no function");
  const BoundNests::Nest *nest = bound.find(anchor);
  if (!nest)
    return refuse("the GEMM's outermost loop is not one of the outermost loops of " + function.getSymName() +
                  " as they stood at the pass's input, and a record is about one of those");
  std::string where = "nest " + std::to_string(nest->ordinal) + " of " + function.getSymName().str();
  prefix = where + ": ";
  if (!nest->binding)
    return refuse("no binding: " + nest->refusal);
  const json::Object *functionRecord = file.function(function.getSymName());
  if (!functionRecord)
    return refuse("no record of function " + function.getSymName());
  const json::Object *record = file.nest(function.getSymName(), nest->ordinal);
  if (!record)
    return refuse("the function's records have no record of this nest");

  // ---------------------------------------------------------------------------------
  // The function's roots, as the record names them.
  // ---------------------------------------------------------------------------------
  const FunctionRoots *roots = bound.roots(function);
  const json::Array *recordRoots = fields.array(*functionRecord, "roots", "function");
  if (!roots || !recordRoots)
    return refuse("");
  if (recordRoots->size() != roots->roots.size())
    return refuse("the record's function has " + std::to_string(recordRoots->size()) + " roots and " +
                  function.getSymName() + " has " + std::to_string(roots->roots.size()) +
                  ": the record is about another version of the function");
  for (auto [id, value] : llvm::enumerate(*recordRoots)) {
    const json::Object *root = value.getAsObject();
    if (!root)
      return refuse("the record is incomplete: a root of the function is no object");
    std::optional<int64_t> number = fields.integer(*root, "root", "roots[]");
    std::optional<StringRef> origin = fields.string(*root, "origin", "roots[]");
    std::optional<StringRef> type = fields.string(*root, "type", "roots[]");
    if (!number || !origin || !type)
      return refuse("");
    const FunctionRoot &mine = roots->roots[id];
    bool same = *number == (int64_t)id && *type == mine.type &&
                *origin == (mine.argument ? "argument" : "allocation");
    if (same && mine.argument) {
      std::optional<int64_t> argument = fields.integer(*root, "argument", "roots[]");
      std::optional<bool> noalias = fields.boolean(*root, "noalias", "roots[]");
      if (!argument || !noalias)
        return refuse("");
      same = *argument == (int64_t)mine.argNumber && *noalias == mine.noalias;
    }
    if (!same)
      return refuse("root " + std::to_string(id) + " of the record's function is not root " + std::to_string(id) +
                    " of " + function.getSymName() + ": the record is about another version of the function");
  }

  // ---------------------------------------------------------------------------------
  // The record: about this nest, complete, verified, and authorizing nothing.
  // ---------------------------------------------------------------------------------
  std::optional<bool> functionAuthorizes = fields.boolean(*functionRecord, "authorizes_lowering", "function");
  std::optional<bool> authorizes = fields.boolean(*record, "authorizes_lowering", "nest");
  if (!functionAuthorizes || !authorizes)
    return refuse("");
  if (*functionAuthorizes || *authorizes)
    return refuse("the record claims to authorize a lowering, and no record this pass reads does");
  const json::Object *binding = fields.object(*record, "binding", "nest");
  if (!binding)
    return refuse("");
  std::optional<StringRef> scheme = fields.string(*binding, "scheme", "binding");
  std::optional<int64_t> width = fields.integer(*binding, "index_width", "binding");
  if (!scheme || !width)
    return refuse("");
  if (*scheme != kNestBindingScheme)
    return refuse("the record's binding is of the scheme " + *scheme + ", and this pass computes " +
                  kNestBindingScheme);
  std::optional<StringRef> sha = binding->getString("sha256");
  if (!sha)
    return refuse("the record has no binding" +
                  (binding->getString("reason") ? ": " + binding->getString("reason")->str() : std::string()));
  if (*sha != nest->binding->sha256)
    return refuse("the record's binding is not this nest's: the record is about another version of "
                  "the nest, or another nest");
  if (*width != (int64_t)indexWidth)
    return refuse("the record's claims are about index values of " + std::to_string(*width) +
                  " bits, and this program's index has " + std::to_string(indexWidth));
  std::optional<StringRef> status = fields.string(*record, "status", "nest");
  std::optional<bool> orderedFold = fields.boolean(*record, "ordered_fold_verified", "nest");
  const json::Array *refusals = fields.array(*record, "refusals", "nest");
  const json::Array *scope = fields.array(*record, "scope", "nest");
  if (!status || !orderedFold || !refusals || !scope)
    return refuse("");
  // Stage 3's tables (unmappedViews): a record VERIFIED_NOT_MAPPED only because the research
  // proposed no closed form for some view; the lowering then reads those views off the nest
  // itself, over its whole static domain.
  bool viewsUnmapped = false, outputMayCollide = false, outputGathered = false, pointwise = false;
  // The second reading (RecordReading::Batches) is of a batched GEMM: none of what follows
  // here, which is the first reading of the records it reads again.
  const bool first = reading == RecordReading::First;
  // exp/k-scatter: a pointwise family, P the three loops and I, J, K empty.
  if (first && unmappedViews && *status == "VERIFIED_NOT_MAPPED")
    if (const json::Object *g = record->getObject("gemm"))
      if (const json::Object *ax = g->getObject("axes")) {
        const json::Array *p = ax->getArray("P");
        pointwise = p && p->size() == 3;
        for (const char *name : {"I", "J", "K"}) {
          const json::Array *list = ax->getArray(name);
          pointwise = pointwise && list && list->empty();
        }
      }
  if (first && unmappedViews && *status == "VERIFIED_NOT_MAPPED" && !refusals->empty()) {
    viewsUnmapped = true;
    for (const json::Value &value : *refusals) {
      std::optional<StringRef> text = value.getAsString();
      if (text && isUnmappedViewRefusal(*text))
        continue;
      // exp/k-scatter: what a pointwise family says of itself, which only the product
      // scatter-add takes.
      if (pointwise && text &&
          (text->starts_with("the coordinates I, J and K are not verified over the scope") ||
           text->starts_with("the family has a batch coordinate (axis P)") ||
           (text->starts_with("axis ") && text->ends_with(" has 0 levels, and a box has one")) ||
           text->contains("(axis P), which is no role of ") ||
           // exp/gather-kscatter: A or B gathered (A[dpA[i]][k]); the lowering reads the
           // gather off the nest and packs it.
           (text->starts_with("dimension ") && text->contains(" gathers at "))))
        continue;
      // exp/general-scatter: what only the scatter-add takes.
      if (text && text->starts_with("two logical outputs may share a cell of C")) {
        outputMayCollide = true;
        continue;
      }
      if (text && text->starts_with("dimension ") && text->contains(" of the view of C gathers at ")) {
        outputGathered = true;
        continue;
      }
      viewsUnmapped = false;
    }
    if (!viewsUnmapped)
      outputMayCollide = outputGathered = pointwise = false;
  }
  // The record's axes I, J and K as a refusal may leave them: one level each, but for an axis
  // a refusal says has none (`saidUnit`), which then has none. With `wantBatch`, at least one
  // level of P; without, none, and at least one of I, J and K has a level. With a batch every
  // one of them may be without: the batch loops are then all the nest's loops, and each of
  // their iterations is one multiply-accumulate.
  auto axesShape = [&](const std::array<bool, 3> &saidUnit, bool wantBatch) {
    const json::Object *g = record->getObject("gemm");
    const json::Object *ax = g ? g->getObject("axes") : nullptr;
    const json::Array *p = ax ? ax->getArray("P") : nullptr;
    bool shape = p && p->empty() == !wantBatch;
    unsigned unit = 0;
    for (unsigned a = 0; a < 3; ++a) {
      const json::Array *list = ax ? ax->getArray(StringRef(&"IJK"[a], 1)) : nullptr;
      shape = shape && list && list->size() == (saidUnit[a] ? 0u : 1u);
      unit += saidUnit[a];
    }
    return shape && (unit < 3 || wantBatch);
  };
  // A batched GEMM: not mapped only for its batch coordinate. One level each for I, J and K
  // and at least one for P; the views keep their closed forms, so this is no viewsUnmapped.
  // An axis of I, J and K may have no level as well (`unitAxes`, below): a refusal then says so.
  // And the record may not prove that two logical outputs are two cells of C ("two logical
  // outputs may share a cell of C": `outputsMayRepeat`): the outputs of two batch iterations
  // may be one cell, as C[i + k][j] is at several k. Nothing of C's cells is then taken on the
  // record's word: the lowering checks that C's view is one to one within each batch iteration,
  // and that every cell's contributions keep their order where a batch loop is moved.
  bool batched = false, unitAxes = false, outputsMayRepeat = false;
  // Whether a batched record leaves every one of I, J and K without a level.
  bool everyAxisUnit = false;
  // A record that says it is batched, or that a coordinate has no level, and something else:
  // the first refusal that is neither, which is then why the record is not read (below).
  std::optional<StringRef> beyondBatchAndUnit;
  bool saysBatchOrUnit = false;
  if (unmappedViews && !viewsUnmapped && *status == "VERIFIED_NOT_MAPPED" && !refusals->empty()) {
    batched = true;
    std::array<bool, 3> saidUnit{false, false, false};
    std::optional<StringRef> mayShare;
    for (const json::Value &value : *refusals) {
      std::optional<StringRef> text = value.getAsString();
      const int unit = text ? unitAxisOfRefusal(*text) : -1;
      const bool batchRefusal = text && isBatchRefusal(*text);
      saysBatchOrUnit = saysBatchOrUnit || unit >= 0 || batchRefusal;
      if (unit >= 0) {
        saidUnit[unit] = true;
      } else if (text && text->starts_with("two logical outputs may share a cell of C")) {
        mayShare = text;
      } else {
        batched = batched && batchRefusal;
        if (!batchRefusal && text && !beyondBatchAndUnit)
          beyondBatchAndUnit = text;
      }
    }
    batched = batched && axesShape(saidUnit, /*wantBatch=*/true);
    unitAxes = batched && (saidUnit[0] || saidUnit[1] || saidUnit[2]);
    everyAxisUnit = batched && saidUnit[0] && saidUnit[1] && saidUnit[2];
    outputsMayRepeat = batched && mayShare;
    // Without a batch, outputs that may share a cell are a reason this reading does not take.
    if (!batched && mayShare && !beyondBatchAndUnit)
      beyondBatchAndUnit = mayShare;
  }
  // Ordered output batches (RecordReading::Batches): a box, one level each for I, J and K and
  // none for P, whose every refusal says that two logical outputs may share a cell of C. The
  // outermost level is read as a batch level and its coordinate as one without a level: for
  // each of its values, in their order, a GEMM over the two others. The nest's iterations then
  // run in the order they ran in (the loop was the outermost, and the batch loops are emitted
  // outermost), and nothing of C's cells is taken on the record's word: the lowering checks
  // that C's view is one to one within each batch iteration, as for any batch.
  bool demoted = false;
  int demotedAxis = -1;
  std::shared_ptr<json::Object> demotedGemm;
  if (!first && unmappedViews && !batched && *status == "VERIFIED_NOT_MAPPED" && !refusals->empty()) {
    bool only = true;
    for (const json::Value &value : *refusals) {
      std::optional<StringRef> text = value.getAsString();
      only = only && text && text->starts_with("two logical outputs may share a cell of C");
    }
    const json::Object *g = record->getObject("gemm");
    const json::Object *ax = g ? g->getObject("axes") : nullptr;
    const json::Array *recordLevels = g ? g->getArray("levels") : nullptr;
    const json::Array *p = ax ? ax->getArray("P") : nullptr;
    const json::Object *outermost =
        recordLevels && recordLevels->size() == 3 ? (*recordLevels)[0].getAsObject() : nullptr;
    std::optional<StringRef> axis = outermost ? outermost->getString("axis") : std::nullopt;
    bool shape = only && p && p->empty() && axis;
    for (unsigned a = 0; a < 3 && shape; ++a) {
      const StringRef name(&"IJK"[a], 1);
      const json::Array *list = ax->getArray(name);
      shape = list && list->size() == 1;
      if (shape && *axis == name && (*list)[0].getAsInteger() == std::optional<int64_t>(0))
        demotedAxis = int(a);
    }
    if (shape && demotedAxis >= 0) {
      demotedGemm = std::make_shared<json::Object>(*g);
      json::Object *level = (*demotedGemm->getArray("levels"))[0].getAsObject();
      json::Object *axes = demotedGemm->getObject("axes");
      (*level)["axis"] = "P";
      (*axes)[StringRef(&"IJK"[demotedAxis], 1)] = json::Array{};
      (*axes)["P"] = json::Array{int64_t(0)};
      demoted = batched = unitAxes = outputsMayRepeat = true;
    }
  }
  // The second reading is of those two kinds of record, and of no other.
  if (!first && !demoted && !everyAxisUnit)
    return refuse("the record has no second reading: it is neither pointwise (every loop a batch loop) nor a "
                  "box whose outputs may share a cell of C");
  // A GEMM one of whose coordinates has one value and no loop: C[i][j] += A[i][0] * B[0][j]
  // (K), a product of one row (I) or of one column (J). The family leaves that axis empty, and
  // the record is not mapped only because "axis X has 0 levels, and a box has one". Its fold,
  // coordinates and views are verified as for a box. The lowering reads the nest's loops, which
  // are the record's levels, and takes the coordinate that has none as one value.
  if (unmappedViews && !viewsUnmapped && !batched && *status == "VERIFIED_NOT_MAPPED" && !refusals->empty()) {
    bool only = true;
    std::array<bool, 3> saidUnit{false, false, false};
    for (const json::Value &value : *refusals) {
      std::optional<StringRef> text = value.getAsString();
      const int unit = text ? unitAxisOfRefusal(*text) : -1;
      if (unit >= 0)
        saidUnit[unit] = true;
      else
        only = false;
    }
    unitAxes = only && axesShape(saidUnit, /*wantBatch=*/false);
  }
  // Whether a level of the record has a stride above 1 (the stride the verified coordinate
  // order gives it): what a guard on the domain may stand for, unread.
  auto stridedLevels = [&]() {
    const json::Object *g = record->getObject("gemm");
    const json::Array *recordLevels = g ? g->getArray("levels") : nullptr;
    bool strided = false;
    if (recordLevels)
      for (const json::Value &value : *recordLevels) {
        const json::Object *level = value.getAsObject();
        std::optional<int64_t> stride = level ? level->getInteger("stride") : std::nullopt;
        strided = strided || (stride && *stride > 1);
      }
    return strided;
  };
  // A coordinate over more than one level, or a loop that repeats the GEMM: not mapped only
  // because an axis has more than one level. The views keep their closed forms. With a level
  // whose stride is above 1, the domain may have a guard as well: a tiling (the tile loop
  // steps by the tile, and each tile's window, min(ii + 4, 10), moves with it), or a digit
  // that steps by more than one. Its text is not read; the lowering reads each loop's step
  // and each window from the nest (`stepped`).
  bool splitAxes = false, splitGuard = false;
  if (unmappedViews && !viewsUnmapped && !batched && !unitAxes && *status == "VERIFIED_NOT_MAPPED" &&
      !refusals->empty()) {
    bool only = true, any = false;
    for (const json::Value &value : *refusals) {
      std::optional<StringRef> text = value.getAsString();
      if (text && isSplitAxisRefusal(*text))
        any = true;
      else if (text && text->starts_with("two logical outputs may share a cell of C"))
        outputsMayRepeat = true;
      else if (text && (text->starts_with("no constant extent: the lower bound of level ") ||
                        text->starts_with("no constant extent: the upper bound of level ")))
        ; // A level whose value is a coordinate over several loops: its window moves with an
          // outer level. The lowering reads the window from the record's level_bounds and
          // refuses a level it cannot read as such.
      else if (text && text->starts_with("the domain has a guard, so it is no box"))
        splitGuard = true;
      else
        only = false;
    }
    splitAxes = only && any && (!splitGuard || stridedLevels());
    if (!splitAxes)
      outputsMayRepeat = splitGuard = false;
  }
  // A loop that steps by more than one: a guard on the domain, and a stride in a level.
  bool stepped = false;
  if (unmappedViews && !viewsUnmapped && !batched && !unitAxes && !splitAxes && *status == "VERIFIED_NOT_MAPPED" &&
      !refusals->empty()) {
    bool only = true, guardRefusal = false, batchRefusal = false;
    for (const json::Value &value : *refusals) {
      std::optional<StringRef> text = value.getAsString();
      if (text && text->starts_with("the domain has a guard, so it is no box"))
        guardRefusal = true;
      else if (text && isBatchRefusal(*text))
        batchRefusal = true;
      else
        only = false;
    }
    const json::Object *g = record->getObject("gemm");
    const json::Object *ax = g ? g->getObject("axes") : nullptr;
    const bool strided = stridedLevels();
    bool shape = ax != nullptr;
    for (const char *name : {"I", "J", "K"}) {
      const json::Array *list = ax ? ax->getArray(name) : nullptr;
      shape = shape && list && list->size() == 1;
    }
    const json::Array *p = ax ? ax->getArray("P") : nullptr;
    shape = shape && p && p->empty() == !batchRefusal;
    stepped = only && guardRefusal && strided && shape;
    batched = stepped && batchRefusal;
  }
  // A split axis whose guard a level's stride stands for: the lowering reads the steps and the
  // windows from the nest.
  if (splitAxes && splitGuard)
    stepped = true;
  // A box whose extents are symbols: not mapped only because the upper bound of a level is a
  // value of the run. One level each for I, J and K, none for P; and the record's own claim
  // that every access is inside its root, under its scope and runtime guard.
  bool dynamicExtents = false;
  if (first && unmappedViews && !viewsUnmapped && !batched && !unitAxes && !splitAxes && !stepped &&
      *status == "VERIFIED_NOT_MAPPED" && !refusals->empty()) {
    bool only = true;
    for (const json::Value &value : *refusals) {
      std::optional<StringRef> text = value.getAsString();
      only = only && text && text->starts_with("no constant extent: the upper bound of level ");
    }
    if (only && axesShape({false, false, false}, /*wantBatch=*/false)) {
      const json::Object *g = record->getObject("gemm");
      const json::Object *bounds = g ? g->getObject("dynamic_bounds") : nullptr;
      const json::Object *inBounds = bounds ? bounds->getObject("in_bounds") : nullptr;
      std::optional<StringRef> boundsStatus = inBounds ? inBounds->getString("status") : std::nullopt;
      std::optional<StringRef> boundsTier = inBounds ? inBounds->getString("tier") : std::nullopt;
      if (!boundsStatus || *boundsStatus != "PROVEN" || !boundsTier || *boundsTier != "SYMBOLIC" ||
          !bounds->getArray("runtime_guard"))
        return refuse("the record's extents are symbols, and it does not prove that every access of the nest "
                      "is inside its root (gemm.dynamic_bounds.in_bounds)");
      dynamicExtents = true;
    }
  }
  if (*status != "VERIFIED" && !viewsUnmapped && !batched && !unitAxes && !splitAxes && !stepped &&
      !dynamicExtents) {
    // The record's first refusal; of a record that is batched or has a coordinate without a
    // level and says more, the first refusal that is neither, since those two alone are read.
    std::string first;
    if (saysBatchOrUnit && beyondBatchAndUnit)
      first = ": " + beyondBatchAndUnit->str();
    else if (!refusals->empty())
      if (std::optional<StringRef> text = (*refusals)[0].getAsString())
        first = ": " + text->str();
    return refuse("the record's status is " + *status + first);
  }
  if (!*orderedFold)
    return refuse("the record does not verify the ordered fold");
  if (!refusals->empty() && !viewsUnmapped && !batched && !unitAxes && !splitAxes && !stepped && !dynamicExtents)
    return refuse("the record has refusals");
  if (!scope->empty() && !dynamicExtents)
    return refuse("the record's claims hold for a range of arguments only, and the lowering is for every value");
  const json::Object *gemm = fields.object(*record, "gemm", "nest");
  if (!gemm)
    return refuse("");
  if (demoted)
    gemm = demotedGemm.get();
  const json::Object *tiers = fields.object(*gemm, "tiers", "gemm");
  const json::Object *theorem = tiers ? fields.object(*tiers, "theorem13", "gemm.tiers") : nullptr;
  if (!theorem)
    return refuse("");
  std::optional<StringRef> t13Status = fields.string(*theorem, "status", "gemm.tiers.theorem13");
  std::optional<StringRef> t13Tier = fields.string(*theorem, "tier", "gemm.tiers.theorem13");
  std::optional<StringRef> t13Logical = fields.string(*theorem, "logical_tier", "gemm.tiers.theorem13");
  std::optional<StringRef> holdsFor = fields.string(*theorem, "holds_for", "gemm.tiers.theorem13");
  if (!t13Status || !t13Tier || !t13Logical || !holdsFor)
    return refuse("");
  if (pointwise && viewsUnmapped && *t13Status == "VERIFIED" && *t13Tier == "SYMBOLIC") {
    // The logical tier speaks of an I, J, K decomposition, which a pointwise family has not;
    // the product scatter-add needs the fold over every event, in order, each once.
    const json::Object *domain = tiers->getObject("domain");
    const json::Object *sym = domain ? domain->getObject("symbolic") : nullptr;
    std::optional<StringRef> dStatus = sym ? sym->getString("status") : std::nullopt;
    std::optional<StringRef> dMult = sym ? sym->getString("multiplicity") : std::nullopt;
    std::optional<bool> dExact = sym ? sym->getBoolean("exact_order") : std::nullopt;
    if (!dStatus || *dStatus != "VERIFIED" || !dMult || *dMult != "UNIT" || !dExact || !*dExact)
      return refuse("the record's family is pointwise, and its domain is not verified exact and of unit "
                    "multiplicity at the symbolic tier");
  } else if (*t13Status != "VERIFIED" || *t13Tier != "SYMBOLIC" || *t13Logical != "SYMBOLIC")
    return refuse("the record's Theorem 13 is " + *t13Status + " at " + *t13Tier + ", logical tier " + *t13Logical +
                  ", and a record is read only when all three are VERIFIED at SYMBOLIC");
  const json::Object *frame = fields.object(*gemm, "frame", "gemm");
  std::optional<int64_t> otherWrites = frame ? fields.integer(*frame, "other_writes", "gemm.frame") : std::nullopt;
  std::optional<bool> box = fields.boolean(*gemm, "box", "gemm");
  std::optional<StringRef> guard = fields.string(*gemm, "guard", "gemm");
  if (!otherWrites || !box || !guard)
    return refuse("");
  if (*otherWrites != 0)
    return refuse("the record says the nest writes memory outside the multiply-accumulate");
  // Ordered output batches are read of a box: the outermost of its three levels is the batch.
  if ((!*box && (demoted || (!(pointwise && viewsUnmapped) && !batched && !unitAxes && !splitAxes && !stepped))) ||
      (*guard != "true" && !stepped))
    return refuse("the record's domain is no box");

  out.usable = true;
  out.where = where;
  out.nest = nest;
  out.function = function;
  out.roots = roots;
  out.functionRecord = functionRecord;
  out.record = record;
  out.gemm = gemm;
  out.holdsFor = holdsFor->str();
  out.viewsUnmapped = viewsUnmapped;
  out.outputMayCollide = outputMayCollide;
  out.outputGathered = outputGathered;
  out.pointwise = pointwise && viewsUnmapped;
  out.batched = batched;
  out.unitAxes = unitAxes;
  out.splitAxes = splitAxes;
  out.outputsMayRepeat = outputsMayRepeat;
  out.stepped = stepped;
  out.demoted = demoted;
  out.dynamicExtents = dynamicExtents;
  out.demotedAxis = demotedAxis;
  out.demotedGemm = std::move(demotedGemm);
  return out;
}

std::string nestRecordElementName(Type type) { return elementName(type); }

std::vector<std::string> nestRecordFlagNames(arith::FastMathFlags flags) { return flagNames(flags); }

} // namespace mlir::systolic
