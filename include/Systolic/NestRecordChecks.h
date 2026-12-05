//===- NestRecordChecks.h - A record of a loop nest, by itself ----*- C++ -*-===//
//
// What a reader of a file of records does before it uses one (the lowering from records,
// stage 3 of docs/GENERALIZED_GEMM_SCOPE.md): the file read once, the bindings of a module's
// outermost loops as the input has them, and the checks of a record by itself
// (checkRecordAtNest): about this nest of this input, complete, verified, and authorizing
// nothing.
//
// Nothing here knows a recognizer: this project has none. A record is gemm-opt's
// (gemm-opt-mlir), and is compared with nothing but the nest in front of it.
//
//===----------------------------------------------------------------------===//
#ifndef SYSTOLIC_NESTRECORDCHECKS_H
#define SYSTOLIC_NESTRECORDCHECKS_H

#include "Systolic/NestBinding.h"

#include "mlir/Dialect/Arith/IR/ArithAttributes.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/IR/BuiltinOps.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/Twine.h"
#include "llvm/Support/JSON.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mlir::systolic {

/// The format of a file of records, as the research tool names it.
constexpr const char *kNestRecordSchema = "generalized-gemm-nest/2";

/// The records of one file, read once.
class NestRecordFile {
public:
  /// Reads `path`: a JSON array of function objects of kNestRecordSchema, no function twice,
  /// no nest twice in a function. Anything else is an error: then it is no file of records.
  static FailureOr<NestRecordFile> load(StringRef path, std::string &error);

  /// The function's object, or null.
  const llvm::json::Object *function(StringRef name) const;
  /// The record of the `ordinal`-th outermost loop of the function, or null.
  const llvm::json::Object *nest(StringRef function, unsigned ordinal) const;

private:
  std::shared_ptr<llvm::json::Value> document;
  llvm::StringMap<const llvm::json::Object *> functions;
  llvm::StringMap<llvm::DenseMap<unsigned, const llvm::json::Object *>> nests;
};

/// The outermost loops of every function of a module, with their bindings, as the module
/// stands when this is called: before anything is lowered.
class BoundNests {
public:
  explicit BoundNests(ModuleOp module);

  struct Nest {
    func::FuncOp function;
    unsigned ordinal = 0;
    std::optional<NestBinding> binding; // Unset: no binding, the reason in `refusal`.
    std::string refusal;
  };
  /// The nest `loop` is the outermost loop of, or null when it is none of them.
  const Nest *find(Operation *loop) const;
  /// The roots of a function, numbered as the binding numbers them.
  const FunctionRoots *roots(func::FuncOp function) const;

private:
  llvm::DenseMap<Operation *, Nest> nestOf;
  llvm::DenseMap<Operation *, FunctionRoots> rootsOf;
};

/// Reads the fields of a record, and says which one is missing or ill-formed. The first
/// failure is kept.
struct NestRecordFields {
  std::string &why;

  void fail(const llvm::Twine &text) {
    if (why.empty())
      why = text.str();
  }
  const llvm::json::Object *object(const llvm::json::Object &in, StringRef key, StringRef where) {
    const llvm::json::Object *value = in.getObject(key);
    if (!value)
      fail("the record is incomplete: `" + where + "." + key + "` is no object");
    return value;
  }
  const llvm::json::Array *array(const llvm::json::Object &in, StringRef key, StringRef where) {
    const llvm::json::Array *value = in.getArray(key);
    if (!value)
      fail("the record is incomplete: `" + where + "." + key + "` is no array");
    return value;
  }
  std::optional<StringRef> string(const llvm::json::Object &in, StringRef key, StringRef where) {
    std::optional<StringRef> value = in.getString(key);
    if (!value)
      fail("the record is incomplete: `" + where + "." + key + "` is no string");
    return value;
  }
  std::optional<int64_t> integer(const llvm::json::Object &in, StringRef key, StringRef where) {
    std::optional<int64_t> value = in.getInteger(key);
    if (!value)
      fail("the record is incomplete: `" + where + "." + key + "` is no integer");
    return value;
  }
  std::optional<bool> boolean(const llvm::json::Object &in, StringRef key, StringRef where) {
    std::optional<bool> value = in.getBoolean(key);
    if (!value)
      fail("the record is incomplete: `" + where + "." + key + "` is no boolean");
    return value;
  }
};

/// A record located for a nest and checked by itself (checkRecordAtNest).
struct RecordAtNest {
  bool usable = false;
  std::string why;   // When it is not: the first check that failed, naming the nest once found.
  std::string where; // "nest N of F"
  const BoundNests::Nest *nest = nullptr;
  func::FuncOp function;
  const FunctionRoots *roots = nullptr;
  const llvm::json::Object *functionRecord = nullptr;
  const llvm::json::Object *record = nullptr;
  const llvm::json::Object *gemm = nullptr;
  std::string holdsFor;
  // With unmappedViews: the record is VERIFIED_NOT_MAPPED, and its every refusal is that the
  // research proposed no closed form for a view.
  bool viewsUnmapped = false;
  // Experimental (exp/general-scatter), with unmappedViews: some refusal says that two
  // logical outputs may share a cell of C (a scatter with collisions), or that C's view
  // gathers at an index that is not mapped. Only the scatter-add takes such a record.
  bool outputMayCollide = false;
  bool outputGathered = false;
  // Experimental (exp/k-scatter), with unmappedViews: the record's family is pointwise (P the
  // three loops, I, J and K empty), its fold verified at the symbolic tier over a domain
  // verified exact and of unit multiplicity. Only the product scatter-add takes it.
  bool pointwise = false;
  // With unmappedViews: the record is VERIFIED_NOT_MAPPED and its every refusal says only that
  // the family has a batch coordinate (axis P) or that a view reads it. Its I, J and K are one
  // level each and Theorem 13 holds at SYMBOLIC with logical tier SYMBOLIC, as for a box; the
  // lowering then keeps the batch loops and lowers the GEMM of each of their iterations. A
  // batch loop need not be the nest's outermost: the lowering takes one among the GEMM's loops
  // when C reads its counter in a dimension of its own (then no two of its iterations write
  // one cell, and moving it out keeps the order of every cell's sum), or else when the order
  // of every cell's contributions is what it was with the loop around the GEMM, run upward or
  // downward, which the lowering evaluates at every iteration of the nest. A refusal may also
  // say that two logical outputs may share a cell of C (`outputsMayRepeat`): the outputs of two
  // batch iterations. C's view is then checked one to one within each batch iteration by the
  // lowering itself.
  bool batched = false;
  // With unmappedViews: the record is VERIFIED_NOT_MAPPED and a refusal says that an axis of I,
  // J or K has no level ("axis K has 0 levels, and a box has one": unitAxisOfRefusal); every
  // other refusal is a batch refusal (then `batched` as well, and its outputs may share a cell
  // as a batch's may). The family leaves that axis
  // empty because the coordinate has one value: a reduction of one term
  // (C[i][j] += A[i][0] * B[0][j]), one row, one column. The other axes have one level each,
  // and Theorem 13 holds at SYMBOLIC with logical tier SYMBOLIC, as for a box. The lowering
  // takes the coordinate as one value with no loop; a loop of the nest that the record has no
  // level for must run exactly once, which the lowering evaluates from its bounds. Without a
  // batch at least one of I, J and K has a level. With one (`batched` as well) all three may be
  // without: the record's levels are then batch levels only, every loop of the nest is a batch
  // loop, and each of their iterations is one multiply-accumulate. A record of three batch
  // levels and no other is pointwise in its first reading (the product scatter-add's), and is
  // read so in its second (RecordReading::Batches). Such a record passes this gate; the
  // lowering takes the nest only when it is allowed to lower an element-wise nest
  // (RecordDrivenOptions::allowScalarElementwise, off by default).
  bool unitAxes = false;
  // With unmappedViews: the record is VERIFIED_NOT_MAPPED and its every refusal says only that
  // an axis of I, J or K has more than one level (isSplitAxisRefusal), or, with such a
  // refusal, that two logical outputs may share a cell of C (`outputsMayRepeat`) or that a
  // level has no constant extent (its bounds move with an outer level). Theorem 13
  // holds at SYMBOLIC with logical tier SYMBOLIC. The lowering then reads from the nest
  // itself what each further level is: the second digit of a coordinate counted over two
  // loops, or a loop that repeats the GEMM (a coordinate all of whose loops repeat it, none
  // read by an index, has one value). With a level whose stride is above 1, a refusal may
  // say that the domain has a guard as well (then `stepped` too): a tiling, whose tile loop
  // steps by the tile and whose windows (min(ii + 4, 10)) the lowering reads from the nest and
  // takes only when they partition the coordinate's range, or a digit that steps.
  bool splitAxes = false;
  bool outputsMayRepeat = false;
  // With unmappedViews: the record is VERIFIED_NOT_MAPPED, a level of it has a stride above 1
  // (the stride the verified coordinate order gives the level), and its every refusal says
  // only that the domain has a guard, or is a batch refusal (then `batched` as well). The
  // guard's text is not read. The lowering reads each loop's step from the nest, which is
  // where the iterations are, and takes the record only when every level's stride is its
  // loop's step. Also set with `splitAxes` when the guard is one of its refusals.
  bool stepped = false;
  // With RecordReading::Batches, a record whose only refusals say that two logical outputs may
  // share a cell of C, its domain a box of one level each for I, J and K (ordered output
  // batches): the record's outermost level is read as a batch level, and the coordinate it was
  // of as one that has no level. `gemm` is then a copy of the record's with that one renaming
  // (the level's axis is P, the axis's list is empty and P's holds the level), kept here, and
  // `batched`, `unitAxes` and `outputsMayRepeat` are set: every check the lowering makes of a
  // batched GEMM is made of it. `demotedAxis` is the axis the level was of (0 I, 1 J, 2 K).
  bool demoted = false;
  // With unmappedViews: the record is VERIFIED_NOT_MAPPED and its every refusal says only that
  // the upper bound of a level is no constant ("no constant extent: the upper bound of level"):
  // a box of one level each for I, J and K whose loops run to a value of the run, an argument
  // of the function or an extent of a root (for i = 0 to %M). Theorem 13 holds at SYMBOLIC
  // with logical tier SYMBOLIC over the record's scope, a range of each such value, and the
  // record proves besides that every access of the nest is inside its root at every value of
  // the index width that is at least 1 and satisfies its runtime guard, the scope aside
  // (gemm.dynamic_bounds.in_bounds PROVEN at SYMBOLIC). Such a record alone may have a scope.
  // The lowering compares each level's upper bound with the nest's own SSA value, and emits
  // the tiles under a run-time test of the guard, at every value of the extents, the nest as
  // written elsewhere (Systolic/DynamicExtentLowering.h, which says what the tiles rest on
  // outside the scope).
  bool dynamicExtents = false;
  int demotedAxis = -1;
  std::shared_ptr<llvm::json::Object> demotedGemm;
};

/// How a record is read. `First` is the reading every record has had. `Batches` is a second
/// reading, asked for by the lowering once the first has found the nest outside what it takes
/// (checkRecordAtNest refuses a record that has no second reading):
///
///   a record whose family is pointwise, P the nest's loops and I, J and K empty, is read as a
///   batched GEMM whose three coordinates each have one value: one multiply-accumulate for
///   each iteration of the batch loops, which stay where they are and in their order
///   (`batched` and `unitAxes`, with every axis of I, J and K without a level). The gate
///   judges the record; whether such an element-wise nest is lowered is the lowering's
///   option, off by default (RecordDrivenOptions::allowScalarElementwise);
///   a record that is a box but for "two logical outputs may share a cell of C" is read as
///   ordered output batches (RecordAtNest::demoted).
///
/// Both readings ask of the record what a batched GEMM is asked: Theorem 13 VERIFIED at
/// SYMBOLIC with logical tier SYMBOLIC, the ordered fold verified, no scope, no other write.
enum class RecordReading { First, Batches };

/// Whether a refusal of a record says only that the family has a batch coordinate (axis P),
/// or that a dimension of a view reads a level of it. A record that is VERIFIED_NOT_MAPPED
/// for such refusals alone is the one the lowering of a batched GEMM reads (`batched`).
bool isBatchRefusal(StringRef text);

/// Whether a refusal of a record says only that an axis of I, J or K has two or more levels:
/// "axis X has N levels, and a box has one".
bool isSplitAxisRefusal(StringRef text);

/// The axis (0 I, 1 J, 2 K) a refusal says has no level, "axis X has 0 levels, and a box has
/// one", or -1 when the refusal says anything else.
int unitAxisOfRefusal(StringRef text);

/// The record of the nest whose outermost loop is `anchor`, and the checks of the record by
/// itself: `anchor` is an outermost loop of its function as the pass received it, with a
/// binding; the file has a record of that nest; the function's roots are the record's; no
/// record claims to authorize; the binding's scheme and hash are the nest's and the claims are
/// at `indexWidth`; VERIFIED, ordered fold verified, no refusals, no scope, Theorem 13 VERIFIED
/// at SYMBOLIC with logical tier SYMBOLIC, no other write, a box with no guard. With
/// `unmappedViews` (stage 3's tables), a record VERIFIED_NOT_MAPPED passes too when its every
/// refusal says only that a view has no affine closed form: none was proposed, or a dimension
/// of the one proposed is not affine.
RecordAtNest checkRecordAtNest(const NestRecordFile &file, const BoundNests &bound, Operation *anchor,
                               unsigned indexWidth, bool unmappedViews,
                               RecordReading reading = RecordReading::First);

/// The research tool's names: of an element type (f32, f64, bvN) and of fast-math flags.
std::string nestRecordElementName(Type type);
std::vector<std::string> nestRecordFlagNames(arith::FastMathFlags flags);

} // namespace mlir::systolic

#endif // SYSTOLIC_NESTRECORDCHECKS_H
