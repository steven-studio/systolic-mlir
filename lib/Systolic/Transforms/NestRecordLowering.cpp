//===- NestRecordLowering.cpp - A GEMM lowered from its record -----------===//
//
// See NestRecordLowering.h. Every check below can only refuse; the first that fails is the
// reason, which names the nest once it is found.
//
//===----------------------------------------------------------------------===//
#include "Systolic/NestRecordLowering.h"

#include "mlir/Dialect/Affine/IR/AffineOps.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/Dialect/Utils/StaticValueUtils.h"
#include "mlir/IR/AffineExpr.h"
#include "mlir/IR/AffineMap.h"
#include "mlir/IR/BuiltinTypes.h"
#include "mlir/Interfaces/LoopLikeInterface.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/bit.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/Support/CheckedArithmetic.h"
#include "llvm/Support/raw_ostream.h"

#include <functional>
#include <limits>

using namespace mlir;
using namespace mlir::systolic;
namespace json = llvm::json;

namespace {

const char *const kAxisName[] = {"I", "J", "K"};
const char *const kOperandName[] = {"A", "B", "C"};
/// Each operand's two roles, as axes (0 I, 1 J, 2 K), in GEMM order: A (I, K), B (K, J), C (I, J).
const unsigned kRolesOf[3][2] = {{0, 2}, {2, 1}, {0, 1}};

// ---------------------------------------------------------------------------------------
// Affine forms of the band's counters, for the formulas.
// ---------------------------------------------------------------------------------------

/// The most batch loops the lowering keeps around a GEMM.
constexpr unsigned kMaxBatchLoops = 3;

/// sum over the band's loops p of coefficient[p] * counter[p], plus constant.
struct Form {
  std::array<int64_t, 3> coefficient{0, 0, 0};
  // Of the counters of the batch loops around the band, outermost first (a batched GEMM).
  std::array<int64_t, kMaxBatchLoops> outer{};
  // A coordinate counted over several loops, its digits (two loops: y = extent of the second
  // * first + second): `coefficient` is then of the first loop's counter and `minor[p][t]` of
  // the loop of digit t + 1, until the loops are read as one coordinate (mergeSplit), after
  // which `minor` is zero as it is everywhere else. Four digits at most.
  std::array<std::array<int64_t, 3>, 3> minor{};
  int64_t constant = 0;

  bool isConstant() const {
    return coefficient[0] == 0 && coefficient[1] == 0 && coefficient[2] == 0 &&
           outer == std::array<int64_t, kMaxBatchLoops>{} && minor == std::array<std::array<int64_t, 3>, 3>{};
  }
  bool operator==(const Form &other) const {
    return coefficient == other.coefficient && outer == other.outer && minor == other.minor &&
           constant == other.constant;
  }
};

std::optional<Form> combine(const Form &a, const Form &b, int64_t sign) {
  Form out;
  for (unsigned p = 0; p < 3; ++p) {
    std::optional<int64_t> term = llvm::checkedMul(sign, b.coefficient[p]);
    std::optional<int64_t> sum = term ? llvm::checkedAdd(a.coefficient[p], *term) : std::nullopt;
    if (!sum)
      return std::nullopt;
    out.coefficient[p] = *sum;
    for (unsigned t = 0; t < 3; ++t) {
      std::optional<int64_t> minorTerm = llvm::checkedMul(sign, b.minor[p][t]);
      std::optional<int64_t> minorSum = minorTerm ? llvm::checkedAdd(a.minor[p][t], *minorTerm) : std::nullopt;
      if (!minorSum)
        return std::nullopt;
      out.minor[p][t] = *minorSum;
    }
  }
  for (unsigned q = 0; q < kMaxBatchLoops; ++q) {
    std::optional<int64_t> term = llvm::checkedMul(sign, b.outer[q]);
    std::optional<int64_t> sum = term ? llvm::checkedAdd(a.outer[q], *term) : std::nullopt;
    if (!sum)
      return std::nullopt;
    out.outer[q] = *sum;
  }
  std::optional<int64_t> term = llvm::checkedMul(sign, b.constant);
  std::optional<int64_t> sum = term ? llvm::checkedAdd(a.constant, *term) : std::nullopt;
  if (!sum)
    return std::nullopt;
  out.constant = *sum;
  return out;
}

std::optional<Form> scaled(const Form &a, int64_t factor) {
  Form out;
  for (unsigned p = 0; p < 3; ++p) {
    std::optional<int64_t> product = llvm::checkedMul(a.coefficient[p], factor);
    if (!product)
      return std::nullopt;
    out.coefficient[p] = *product;
    for (unsigned t = 0; t < 3; ++t) {
      std::optional<int64_t> minorProduct = llvm::checkedMul(a.minor[p][t], factor);
      if (!minorProduct)
        return std::nullopt;
      out.minor[p][t] = *minorProduct;
    }
  }
  for (unsigned q = 0; q < kMaxBatchLoops; ++q) {
    std::optional<int64_t> product = llvm::checkedMul(a.outer[q], factor);
    if (!product)
      return std::nullopt;
    out.outer[q] = *product;
  }
  std::optional<int64_t> product = llvm::checkedMul(a.constant, factor);
  if (!product)
    return std::nullopt;
  out.constant = *product;
  return out;
}

std::string formText(const Form &form) {
  std::string out;
  for (unsigned q = 0; q < kMaxBatchLoops; ++q)
    if (form.outer[q] != 0)
      out += (out.empty() ? "" : " + ") + std::to_string(form.outer[q]) + " * batch loop " + std::to_string(q);
  for (unsigned p = 0; p < 3; ++p)
    if (form.coefficient[p] != 0)
      out += (out.empty() ? "" : " + ") + std::to_string(form.coefficient[p]) + " * loop " + std::to_string(p);
  return out.empty() ? std::to_string(form.constant) : out + " + " + std::to_string(form.constant);
}

/// A form at a point of the band's counters, or nothing when 64 bits overflow.
std::optional<int64_t> formAt(const Form &form, ArrayRef<int64_t> point) {
  std::optional<int64_t> value = form.constant;
  for (unsigned p = 0; p < point.size() && p < 3 && value; ++p) {
    std::optional<int64_t> term = llvm::checkedMul(form.coefficient[p], point[p]);
    value = term ? llvm::checkedAdd(*value, *term) : std::nullopt;
  }
  return value;
}

/// An affine expression as a form, its dimensions and symbols being `operands` (dimensions
/// first): constants, sums and products by a constant only.
std::optional<Form> formOfExpr(AffineExpr expr, ArrayRef<Form> operands, unsigned numDims) {
  if (auto constant = dyn_cast<AffineConstantExpr>(expr)) {
    Form form;
    form.constant = constant.getValue();
    return form;
  }
  if (auto dim = dyn_cast<AffineDimExpr>(expr))
    return dim.getPosition() < operands.size() ? std::optional<Form>(operands[dim.getPosition()]) : std::nullopt;
  if (auto symbol = dyn_cast<AffineSymbolExpr>(expr))
    return numDims + symbol.getPosition() < operands.size()
               ? std::optional<Form>(operands[numDims + symbol.getPosition()])
               : std::nullopt;
  auto binary = dyn_cast<AffineBinaryOpExpr>(expr);
  if (!binary)
    return std::nullopt;
  std::optional<Form> a = formOfExpr(binary.getLHS(), operands, numDims);
  std::optional<Form> b = formOfExpr(binary.getRHS(), operands, numDims);
  if (!a || !b)
    return std::nullopt;
  if (binary.getKind() == AffineExprKind::Add)
    return combine(*a, *b, 1);
  if (binary.getKind() == AffineExprKind::Mul && (a->isConstant() || b->isConstant())) {
    const Form &scaled = a->isConstant() ? *b : *a;
    const int64_t by = a->isConstant() ? a->constant : b->constant;
    Form out;
    for (unsigned p = 0; p < 3; ++p) {
      std::optional<int64_t> c = llvm::checkedMul(scaled.coefficient[p], by);
      if (!c)
        return std::nullopt;
      out.coefficient[p] = *c;
      for (unsigned t = 0; t < 3; ++t) {
        std::optional<int64_t> m = llvm::checkedMul(scaled.minor[p][t], by);
        if (!m)
          return std::nullopt;
        out.minor[p][t] = *m;
      }
    }
    for (unsigned q = 0; q < kMaxBatchLoops; ++q) {
      std::optional<int64_t> c = llvm::checkedMul(scaled.outer[q], by);
      if (!c)
        return std::nullopt;
      out.outer[q] = *c;
    }
    std::optional<int64_t> c = llvm::checkedMul(scaled.constant, by);
    if (!c)
      return std::nullopt;
    out.constant = *c;
    return out;
  }
  return std::nullopt;
}

/// The value of an index as an affine form of the band's counters, read from the nest's own
/// operations: the counters, the indices its loops carry and step by a constant, integer
/// constants, addi, subi, muli by a constant, and affine.apply of such. Nothing else is read
/// as a form.
class Forms {
public:
  /// `carried`: each index a loop of the band carries and steps by a constant, as the form of
  /// the counters the band's reader found for it (IndexRecurrence).
  Forms(ArrayRef<Value> counters, const llvm::DenseMap<Value, Form> &carried)
      : counters(counters.begin(), counters.end()), carried(carried) {}

  std::optional<Form> of(Value value, unsigned depth = 0) {
    if (depth > 64)
      return std::nullopt;
    if (auto found = carried.find(value); found != carried.end())
      return found->second;
    for (unsigned p = 0; p < counters.size(); ++p)
      if (value == counters[p]) {
        Form form;
        form.coefficient[p] = 1;
        return form;
      }
    Operation *op = value.getDefiningOp();
    if (!op)
      return std::nullopt;
    if (auto constant = dyn_cast<arith::ConstantOp>(op)) {
      auto attr = dyn_cast<IntegerAttr>(constant.getValue());
      if (!attr || !(attr.getType().isIndex() || attr.getType().isInteger(64)))
        return std::nullopt;
      Form form;
      form.constant = attr.getValue().getSExtValue();
      return form;
    }
    if (auto addi = dyn_cast<arith::AddIOp>(op)) {
      std::optional<Form> a = of(addi.getLhs(), depth + 1), b = of(addi.getRhs(), depth + 1);
      return a && b ? combine(*a, *b, 1) : std::nullopt;
    }
    if (auto subi = dyn_cast<arith::SubIOp>(op)) {
      std::optional<Form> a = of(subi.getLhs(), depth + 1), b = of(subi.getRhs(), depth + 1);
      return a && b ? combine(*a, *b, -1) : std::nullopt;
    }
    if (auto muli = dyn_cast<arith::MulIOp>(op)) {
      std::optional<Form> a = of(muli.getLhs(), depth + 1), b = of(muli.getRhs(), depth + 1);
      if (!a || !b)
        return std::nullopt;
      if (b->isConstant())
        return scaled(*a, b->constant);
      if (a->isConstant())
        return scaled(*b, a->constant);
      return std::nullopt;
    }
    if (auto apply = dyn_cast<affine::AffineApplyOp>(op)) {
      AffineMap map = apply.getAffineMap();
      if (map.getNumResults() != 1)
        return std::nullopt;
      return ofExpr(map.getResult(0), map.getNumDims(), apply.getMapOperands(), depth + 1);
    }
    return std::nullopt;
  }

  /// An affine expression over `operands` (the first `numDims` its dims, the rest its symbols).
  std::optional<Form> ofExpr(AffineExpr expr, unsigned numDims, ValueRange operands, unsigned depth = 0) {
    if (auto dim = dyn_cast<AffineDimExpr>(expr))
      return dim.getPosition() < numDims ? of(operands[dim.getPosition()], depth + 1) : std::nullopt;
    if (auto symbol = dyn_cast<AffineSymbolExpr>(expr)) {
      unsigned at = numDims + symbol.getPosition();
      return at < operands.size() ? of(operands[at], depth + 1) : std::nullopt;
    }
    if (auto constant = dyn_cast<AffineConstantExpr>(expr)) {
      Form form;
      form.constant = constant.getValue();
      return form;
    }
    auto binary = dyn_cast<AffineBinaryOpExpr>(expr);
    if (!binary)
      return std::nullopt;
    std::optional<Form> a = ofExpr(binary.getLHS(), numDims, operands, depth + 1);
    std::optional<Form> b = ofExpr(binary.getRHS(), numDims, operands, depth + 1);
    if (!a || !b)
      return std::nullopt;
    switch (expr.getKind()) {
    case AffineExprKind::Add:
      return combine(*a, *b, 1);
    case AffineExprKind::Mul:
      if (b->isConstant())
        return scaled(*a, b->constant);
      if (a->isConstant())
        return scaled(*b, a->constant);
      return std::nullopt;
    default:
      return std::nullopt; // floordiv, ceildiv, mod: no affine form
    }
  }

private:
  SmallVector<Value, 3> counters;
  const llvm::DenseMap<Value, Form> &carried;
};

// ---------------------------------------------------------------------------------------
// The nest's index arithmetic at one iteration, for the tables.
// ---------------------------------------------------------------------------------------

bool isSixtyFour(Type type) { return type.isIndex() || type.isInteger(64); }

/// Integer arithmetic of 64 bits, checked: overflow, a division by zero, a shift by more than
/// the width are errors, never a value.
std::optional<int64_t> floorDivision(int64_t a, int64_t b) {
  if (b == 0 || (a == std::numeric_limits<int64_t>::min() && b == -1))
    return std::nullopt;
  int64_t q = a / b;
  if ((a % b != 0) && ((a < 0) != (b < 0)))
    --q;
  return q;
}
std::optional<int64_t> ceilDivision(int64_t a, int64_t b) {
  if (b == 0 || (a == std::numeric_limits<int64_t>::min() && b == -1))
    return std::nullopt;
  int64_t q = a / b;
  if ((a % b != 0) && ((a < 0) == (b < 0)))
    ++q;
  return q;
}

/// The nest's index arithmetic, evaluated at iterations of the band: the backward slice of
/// the addresses is checked once (admit), then run per iteration (run). Admitted: the band's
/// counters, the indices its loops carry and step by a constant, integer constants of 64 bits, and arith and affine integer operations on index
/// and i64 values. Refused: a load (the address would depend on memory), a value from outside
/// the nest that is no constant (an argument: known only at run time), any other operation,
/// any other type.
class Evaluator {
public:
  /// `carried`: each index a loop of the band carries and steps by a constant, as its form of
  /// the counters; its value at an iteration is that form's, as a counter's is the point's.
  Evaluator(ArrayRef<Value> counters, Operation *band, const llvm::DenseMap<Value, Form> &carried)
      : band(band) {
    for (auto [p, counter] : llvm::enumerate(counters))
      slot[counter] = p;
    values.assign(counters.size(), 0);
    for (const auto &entry : carried) {
      slot[entry.first] = values.size();
      derived.push_back({(unsigned)values.size(), entry.second});
      values.push_back(0);
    }
  }

  /// Takes `value`'s slice into the program, or says why it cannot be evaluated.
  LogicalResult admit(Value value, StringRef what, std::string &why) {
    if (slot.count(value))
      return success();
    Operation *op = value.getDefiningOp();
    if (!op) {
      why = (what + " depends on a value that is no counter of the band's loops (an argument of the function: "
                    "known only at run time)")
                .str();
      return failure();
    }
    if (!isSixtyFour(value.getType())) {
      why = (what + " is computed in " + printed(value.getType()) +
             ", and the tables evaluate index and i64 arithmetic only")
                .str();
      return failure();
    }
    const bool inside = band->isAncestor(op);
    if (auto constant = dyn_cast<arith::ConstantOp>(op)) {
      if (!isa<IntegerAttr>(constant.getValue())) {
        why = (what + " uses a constant that is no integer").str();
        return failure();
      }
    } else if (!inside) {
      why = (what + " depends on a value computed before the nest (" + op->getName().getStringRef() +
             "): known only at run time")
                .str();
      return failure();
    } else if (isa<memref::LoadOp, affine::AffineLoadOp>(op)) {
      why = (what + " depends on memory (a load of " + printed(op->getOperand(0).getType()) +
             "): the address is data, not arithmetic of the counters")
                .str();
      return failure();
    } else if (!isa<arith::AddIOp, arith::SubIOp, arith::MulIOp, arith::DivSIOp, arith::DivUIOp,
                    arith::CeilDivSIOp, arith::FloorDivSIOp, arith::RemSIOp, arith::RemUIOp, arith::MinSIOp,
                    arith::MaxSIOp, arith::MinUIOp, arith::MaxUIOp, arith::AndIOp, arith::OrIOp, arith::XOrIOp,
                    arith::ShLIOp, arith::ShRSIOp, arith::ShRUIOp, arith::IndexCastOp, arith::IndexCastUIOp,
                    affine::AffineApplyOp, affine::AffineMinOp, affine::AffineMaxOp>(op)) {
      why = (what + " uses " + op->getName().getStringRef() + ", which the tables do not evaluate").str();
      return failure();
    }
    for (Value operand : op->getOperands()) {
      if (!isSixtyFour(operand.getType())) {
        why = (what + " is computed from " + printed(operand.getType()) +
               ", and the tables evaluate index and i64 arithmetic only")
                  .str();
        return failure();
      }
      if (failed(admit(operand, what, why)))
        return failure();
    }
    if (op->getNumResults() != 1)
      return failure();
    if (!slot.count(op->getResult(0))) {
      slot[op->getResult(0)] = values.size();
      values.push_back(0);
      program.push_back(op);
    }
    return success();
  }

  /// Runs the program at `point` (the counters' values). False with `why` on an error.
  bool run(ArrayRef<int64_t> point, std::string &why) {
    for (unsigned p = 0; p < point.size(); ++p)
      values[p] = point[p];
    for (const auto &[at, form] : derived) {
      std::optional<int64_t> value = form.constant;
      for (unsigned p = 0; p < point.size() && value; ++p) {
        std::optional<int64_t> term = llvm::checkedMul(form.coefficient[p], point[p]);
        value = term ? llvm::checkedAdd(*value, *term) : std::nullopt;
      }
      if (!value) {
        why = "a carried index overflows 64-bit arithmetic at the iteration (" + pointText(point) + ")";
        return false;
      }
      values[at] = *value;
    }
    for (Operation *op : program) {
      std::optional<int64_t> result = evaluate(op);
      if (!result) {
        why = "the address arithmetic fails at the iteration (" + pointText(point) + "): " +
              op->getName().getStringRef().str() + " overflows, divides by zero or shifts too far";
        return false;
      }
      values[slot[op->getResult(0)]] = *result;
    }
    return true;
  }

  int64_t valueOf(Value value) const { return values[slot.lookup(value)]; }

  static std::string pointText(ArrayRef<int64_t> point) {
    std::string out;
    for (int64_t v : point)
      out += (out.empty() ? "" : ", ") + std::to_string(v);
    return out;
  }

private:
  static std::string printed(Type type) {
    std::string text;
    llvm::raw_string_ostream os(text);
    type.print(os);
    return text;
  }

  int64_t operandValue(Operation *op, unsigned i) const { return values[slot.lookup(op->getOperand(i))]; }

  std::optional<int64_t> evaluate(Operation *op) {
    if (auto constant = dyn_cast<arith::ConstantOp>(op))
      return cast<IntegerAttr>(constant.getValue()).getValue().getSExtValue();
    auto binary = [&](auto f) -> std::optional<int64_t> { return f(operandValue(op, 0), operandValue(op, 1)); };
    if (isa<arith::AddIOp>(op))
      return binary([](int64_t a, int64_t b) { return llvm::checkedAdd(a, b); });
    if (isa<arith::SubIOp>(op))
      return binary([](int64_t a, int64_t b) { return llvm::checkedSub(a, b); });
    if (isa<arith::MulIOp>(op))
      return binary([](int64_t a, int64_t b) { return llvm::checkedMul(a, b); });
    if (isa<arith::DivSIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> {
        if (b == 0 || (a == std::numeric_limits<int64_t>::min() && b == -1))
          return std::nullopt;
        return a / b;
      });
    if (isa<arith::RemSIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> {
        if (b == 0)
          return std::nullopt;
        return b == -1 ? 0 : a % b;
      });
    if (isa<arith::DivUIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> {
        if (b == 0)
          return std::nullopt;
        return int64_t(uint64_t(a) / uint64_t(b));
      });
    if (isa<arith::RemUIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> {
        if (b == 0)
          return std::nullopt;
        return int64_t(uint64_t(a) % uint64_t(b));
      });
    if (isa<arith::FloorDivSIOp>(op))
      return binary([](int64_t a, int64_t b) { return floorDivision(a, b); });
    if (isa<arith::CeilDivSIOp>(op))
      return binary([](int64_t a, int64_t b) { return ceilDivision(a, b); });
    if (isa<arith::MinSIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> { return std::min(a, b); });
    if (isa<arith::MaxSIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> { return std::max(a, b); });
    if (isa<arith::MinUIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> {
        return uint64_t(a) < uint64_t(b) ? a : b;
      });
    if (isa<arith::MaxUIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> {
        return uint64_t(a) < uint64_t(b) ? b : a;
      });
    if (isa<arith::AndIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> { return a & b; });
    if (isa<arith::OrIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> { return a | b; });
    if (isa<arith::XOrIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> { return a ^ b; });
    if (isa<arith::ShLIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> {
        if (b < 0 || b > 62)
          return std::nullopt;
        return llvm::checkedMul(a, int64_t(1) << b);
      });
    if (isa<arith::ShRSIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> {
        if (b < 0 || b > 63)
          return std::nullopt;
        return a >> b;
      });
    if (isa<arith::ShRUIOp>(op))
      return binary([](int64_t a, int64_t b) -> std::optional<int64_t> {
        if (b < 0 || b > 63)
          return std::nullopt;
        return int64_t(uint64_t(a) >> b);
      });
    if (isa<arith::IndexCastOp, arith::IndexCastUIOp>(op))
      return operandValue(op, 0); // index and i64 alike: 64 bits each (the program's index width)
    if (auto apply = dyn_cast<affine::AffineApplyOp>(op)) {
      AffineMap map = apply.getAffineMap();
      if (map.getNumResults() != 1)
        return std::nullopt;
      return affineValue(map.getResult(0), map.getNumDims(), op);
    }
    if (auto min = dyn_cast<affine::AffineMinOp>(op))
      return extreme(min.getMap(), op, /*greatest=*/false);
    if (auto max = dyn_cast<affine::AffineMaxOp>(op))
      return extreme(max.getMap(), op, /*greatest=*/true);
    return std::nullopt;
  }

  std::optional<int64_t> extreme(AffineMap map, Operation *op, bool greatest) {
    std::optional<int64_t> out;
    for (AffineExpr result : map.getResults()) {
      std::optional<int64_t> value = affineValue(result, map.getNumDims(), op);
      if (!value)
        return std::nullopt;
      out = !out ? *value : (greatest ? std::max(*out, *value) : std::min(*out, *value));
    }
    return out;
  }

  /// An affine expression over the operands of `op` (dims, then symbols), with the affine
  /// dialect's own division: floordiv, ceildiv and mod by a positive constant.
  std::optional<int64_t> affineValue(AffineExpr expr, unsigned numDims, Operation *op) {
    if (auto dim = dyn_cast<AffineDimExpr>(expr))
      return operandValue(op, dim.getPosition());
    if (auto symbol = dyn_cast<AffineSymbolExpr>(expr))
      return operandValue(op, numDims + symbol.getPosition());
    if (auto constant = dyn_cast<AffineConstantExpr>(expr))
      return constant.getValue();
    auto binary = dyn_cast<AffineBinaryOpExpr>(expr);
    if (!binary)
      return std::nullopt;
    std::optional<int64_t> a = affineValue(binary.getLHS(), numDims, op);
    std::optional<int64_t> b = affineValue(binary.getRHS(), numDims, op);
    if (!a || !b)
      return std::nullopt;
    switch (expr.getKind()) {
    case AffineExprKind::Add:
      return llvm::checkedAdd(*a, *b);
    case AffineExprKind::Mul:
      return llvm::checkedMul(*a, *b);
    case AffineExprKind::FloorDiv:
      return *b > 0 ? floorDivision(*a, *b) : std::nullopt;
    case AffineExprKind::CeilDiv:
      return *b > 0 ? ceilDivision(*a, *b) : std::nullopt;
    case AffineExprKind::Mod: {
      if (*b <= 0)
        return std::nullopt;
      int64_t r = *a % *b;
      return r < 0 ? r + *b : r;
    }
    default:
      return std::nullopt;
    }
  }

  Operation *band;
  llvm::DenseMap<Value, unsigned> slot;
  SmallVector<int64_t> values;
  SmallVector<Operation *> program;
  SmallVector<std::pair<unsigned, Form>> derived; // the carried indices: slot and form
};

// ---------------------------------------------------------------------------------------
// An index a loop carries and steps by a constant.
// ---------------------------------------------------------------------------------------

/// An index recurrence of a loop of the band: a value of index type the loop carries from one
/// iteration to the next, started at an arith.constant on every entry of the loop, whose next
/// value is itself plus or minus a constant (an arith.addi or arith.subi of the loop's body),
/// and whose last value, the loop's result, has no use. The loop's counter steps by 1 from its
/// lower bound, so at the iteration whose counter is k the value is
/// start + step * (k - lower): an affine form of the counter, read here from the IR and never
/// from the record. (The record's view must then be that form, as for any index.)
struct IndexRecurrence {
  Value inBody;                // the value the body reads
  int64_t start = 0, step = 0;
  Operation *update = nullptr; // the addi or subi whose result is handed to the next iteration
};

/// The constant by which `next` steps `carried`, or nothing.
std::optional<int64_t> constantStep(Value next, Value carried, Operation *&update) {
  if (auto add = next.getDefiningOp<arith::AddIOp>()) {
    update = add.getOperation();
    if (add.getLhs() == carried)
      return getConstantIntValue(add.getRhs());
    if (add.getRhs() == carried)
      return getConstantIntValue(add.getLhs());
    return std::nullopt;
  }
  if (auto sub = next.getDefiningOp<arith::SubIOp>()) {
    update = sub.getOperation();
    std::optional<int64_t> by = sub.getLhs() == carried ? getConstantIntValue(sub.getRhs()) : std::nullopt;
    if (!by || *by == std::numeric_limits<int64_t>::min())
      return std::nullopt;
    return -*by;
  }
  return std::nullopt;
}

/// Carried value `n` of a loop as an index recurrence, or nothing and why not (`what` names the
/// loop). `init` is what the loop starts it at, `inBody` what the body reads, `next` what the
/// body hands to the next iteration, `result` the loop's result for it.
std::optional<IndexRecurrence> readIndexRecurrence(unsigned n, Value init, Value inBody, Value next, Value result,
                                                   std::string &why) {
  std::string value = "value " + std::to_string(n);
  if (!inBody.getType().isIndex()) {
    std::string type;
    llvm::raw_string_ostream(type) << inBody.getType();
    why = value + " has type " + type + ", and the record's lowering takes a carried index only";
    return std::nullopt;
  }
  IndexRecurrence out;
  out.inBody = inBody;
  std::optional<int64_t> start = getConstantIntValue(init);
  if (!start) {
    why = value + " starts at a value that is no constant: known only at run time";
    return std::nullopt;
  }
  out.start = *start;
  std::optional<int64_t> step = constantStep(next, inBody, out.update);
  if (!step) {
    why = value + " is not stepped by a constant: the loop hands on another value than itself plus or minus "
                  "a constant";
    return std::nullopt;
  }
  out.step = *step;
  if (!result.use_empty()) {
    why = value + " has its last value read by the code after the loop, and the lowering would remove the loop "
                  "that makes it";
    return std::nullopt;
  }
  return out;
}

/// The index recurrences of an scf.for that carries values, or nothing and why not.
std::optional<SmallVector<IndexRecurrence, 2>> readCarriedIndices(scf::ForOp loop, std::string &why) {
  SmallVector<IndexRecurrence, 2> out;
  Operation *yield = loop.getBody()->getTerminator();
  for (unsigned n = 0, e = loop.getInitArgs().size(); n < e; ++n) {
    Value inBody = loop.getRegionIterArgs()[n];
    if (!inBody.getType().isIntOrIndex()) {
      why = "a loop of the nest (scf.for) carries values from one iteration to the next (iter_args): its "
            "reduction is held in a value, not in memory, and the record's lowering takes reductions in memory "
            "only";
      return std::nullopt;
    }
    std::string reason;
    std::optional<IndexRecurrence> one =
        readIndexRecurrence(n, loop.getInitArgs()[n], inBody, yield->getOperand(n), loop->getResult(n), reason);
    if (!one) {
      why = "a loop of the nest (scf.for) carries values from one iteration to the next (iter_args), and the "
            "record's lowering takes of them an index started at a constant and stepped by a constant only: " +
            reason;
      return std::nullopt;
    }
    out.push_back(*one);
  }
  return out;
}

// ---------------------------------------------------------------------------------------
// A counting scf.while.
// ---------------------------------------------------------------------------------------

/// What an scf.while is to the band when it is a counting loop. One of its carried values is
/// the counter, of index type, started at the constant `lower`: the one its comparison reads
/// (the only one, when it carries one value). Every other carried value is an index recurrence
/// (IndexRecurrence). Its before region holds constants, one comparison of the counter with a
/// constant, and scf.condition handing every carried value on as it is. The comparison is counter < upper (slt or ult with the counter first, sgt or ugt
/// with the bound first), or counter != upper (ne, either way round) with lower <= upper. Its
/// after region, whose argument is the counter the body reads, yields counter + 1, by an
/// arith.addi of that region. Its result, the counter's last value, has no use. Such a loop
/// runs its body once for each value from lower to upper - 1, in that order, and stops (no
/// value of the counter leaves [lower, upper], so nothing wraps): what an scf.for with these
/// bounds and step 1 does. (Reading a loop here does not verify it: a nest is lowered only with
/// a verified record. For a counter != upper loop the research's termination certificate holds
/// counter <= upper, which its proposer makes for such a comparison.)
struct CountingWhile {
  Value counter;                  // the after region's argument
  int64_t lower = 0, upper = 0;
  Operation *increment = nullptr; // the arith.addi whose result is yielded
  SmallVector<IndexRecurrence, 2> carried; // the other carried values
};

/// Each value an scf.while carries from one iteration to the next, said for what it is.
std::string describeCarried(scf::WhileOp loop) {
  Block *before = loop.getBeforeBody(), *after = loop.getAfterBody();
  scf::ConditionOp condition = loop.getConditionOp();
  Operation *yield = after->getTerminator();
  std::string text;
  llvm::raw_string_ostream os(text);
  for (unsigned n = 0, e = loop.getInits().size(); n < e; ++n) {
    Type type = before->getArgument(n).getType();
    // Handed on in place: the body's argument n is the before region's argument n.
    bool inPlace = n < condition.getArgs().size() && condition.getArgs()[n] == before->getArgument(n) &&
                   n < after->getNumArguments() && n < yield->getNumOperands();
    Value next = n < yield->getNumOperands() ? yield->getOperand(n) : Value();
    os << (n ? "; " : "") << "value " << n << " (" << type << ") ";
    if (inPlace && next == after->getArgument(n)) {
      os << "is carried unchanged";
    } else if (!type.isIntOrIndex()) {
      os << "is updated by the loop: a reduction or datum held in a value, not in memory";
    } else if (auto add = next ? next.getDefiningOp<arith::AddIOp>() : arith::AddIOp();
               inPlace && add &&
               ((add.getLhs() == after->getArgument(n) && getConstantIntValue(add.getRhs())) ||
                (add.getRhs() == after->getArgument(n) && getConstantIntValue(add.getLhs())))) {
      os << "is stepped by a constant";
    } else {
      os << "is updated by the loop otherwise";
    }
  }
  return text;
}

/// The counting loop `loop` is, or nothing and why not.
std::optional<CountingWhile> readCountingWhile(scf::WhileOp loop, std::string &why) {
  auto refuse = [&](const llvm::Twine &text) -> std::optional<CountingWhile> {
    why = ("a loop of the nest (scf.while) " + text).str();
    return std::nullopt;
  };
  if (loop.getInits().empty())
    return refuse("carries no value from one iteration to the next: it has no counter, and the record's lowering "
                  "takes a counting loop");
  Block *before = loop.getBeforeBody(), *after = loop.getAfterBody();
  const unsigned count = loop.getInits().size();
  auto notCounting = [&](const llvm::Twine &text) {
    return refuse("carries " + llvm::Twine(count) +
                  " values from one iteration to the next, and the record's lowering takes a counting loop, "
                  "which carries its counter and indices stepped by a constant only: " + text);
  };
  // The counter: the carried value the before region's comparison reads; with one carried value,
  // that one (and the checks below say what is wrong with it).
  unsigned c = 0;
  if (count != 1) {
    SmallVector<unsigned, 2> read;
    unsigned comparisons = 0;
    for (Operation &op : before->without_terminator())
      if (auto cmp = dyn_cast<arith::CmpIOp>(op)) {
        ++comparisons;
        for (unsigned n = 0; n < count; ++n)
          if (cmp.getLhs() == before->getArgument(n) || cmp.getRhs() == before->getArgument(n))
            read.push_back(n);
      }
    if (comparisons != 1 || read.size() != 1)
      return notCounting("its before region's comparison does not read exactly one of them, the counter, and "
                         "a constant; " + describeCarried(loop));
    c = read[0];
  }
  Value counter = before->getArgument(c);
  if (!counter.getType().isIndex()) {
    std::string type;
    llvm::raw_string_ostream(type) << counter.getType();
    return refuse("carries a value of type " + type + ", and a counting loop's counter is an index");
  }
  std::optional<int64_t> lower = getConstantIntValue(loop.getInits()[c]);
  if (!lower)
    return refuse("starts its counter at a value that is no constant: known only at run time");
  // The before region: constants, one comparison, scf.condition.
  scf::ConditionOp condition = loop.getConditionOp();
  arith::CmpIOp compare;
  for (Operation &op : before->without_terminator()) {
    if (isa<arith::ConstantOp>(op))
      continue;
    auto cmp = dyn_cast<arith::CmpIOp>(op);
    if (!cmp || compare)
      return refuse("computes more in its before region than one comparison of its counter (" +
                    op.getName().getStringRef() + "), and a counting loop's holds that comparison and constants");
    compare = cmp;
  }
  if (!compare || condition.getCondition() != compare.getResult())
    return refuse("does not go on by one comparison of its counter with a constant");
  if (condition.getArgs().size() != count || condition.getArgs()[c] != counter)
    return refuse("does not hand its counter to its body as it is: scf.condition forwards another value");
  std::optional<int64_t> upper;
  bool isUnsigned = false, isNotEqual = false;
  arith::CmpIPredicate predicate = compare.getPredicate();
  if (compare.getLhs() == counter &&
      (predicate == arith::CmpIPredicate::slt || predicate == arith::CmpIPredicate::ult)) {
    upper = getConstantIntValue(compare.getRhs());
    isUnsigned = predicate == arith::CmpIPredicate::ult;
  } else if (compare.getRhs() == counter &&
             (predicate == arith::CmpIPredicate::sgt || predicate == arith::CmpIPredicate::ugt)) {
    upper = getConstantIntValue(compare.getLhs());
    isUnsigned = predicate == arith::CmpIPredicate::ugt;
  } else if (predicate == arith::CmpIPredicate::ne && (compare.getLhs() == counter) != (compare.getRhs() == counter)) {
    upper = getConstantIntValue(compare.getLhs() == counter ? compare.getRhs() : compare.getLhs());
    isNotEqual = true;
  } else {
    return refuse("does not go on while its counter is below a bound: its condition is not counter < bound "
                  "(slt or ult), bound > counter (sgt or ugt) or counter != bound (ne)");
  }
  if (!upper)
    return refuse("compares its counter with a bound that is no constant: known only at run time");
  if (isUnsigned && (*lower < 0 || *upper < 0))
    return refuse("compares its counter with its bound unsigned, and one of them is negative");
  if (isNotEqual && *lower > *upper)
    return refuse("goes on while its counter differs from a bound below its start: it does not stop at the bound");
  // The after region: its argument is the counter, and counter + 1 is yielded.
  Value inBody = after->getArgument(c);
  Operation *yield = after->getTerminator();
  auto add = yield->getOperand(c).getDefiningOp<arith::AddIOp>();
  // (An addition of the after region's argument is an operation of that region: no other can
  // read the argument and be read by the region's scf.yield.)
  bool plusOne = add && ((add.getLhs() == inBody && getConstantIntValue(add.getRhs()) == std::optional<int64_t>(1)) ||
                         (add.getRhs() == inBody && getConstantIntValue(add.getLhs()) == std::optional<int64_t>(1)));
  if (!plusOne)
    return refuse("does not step its counter by 1: its after region yields another value than counter + 1");
  if (!loop->getResult(c).use_empty())
    return refuse("gives its counter's last value to the code after it, and the lowering would remove the loop "
                  "that makes it");
  CountingWhile out;
  // The other carried values: index recurrences, handed to the body as they are.
  for (unsigned n = 0; n < count; ++n) {
    if (n == c)
      continue;
    std::string reason;
    std::optional<IndexRecurrence> one;
    if (condition.getArgs()[n] != before->getArgument(n))
      reason = "value " + std::to_string(n) + " is not handed to the body as it is: scf.condition forwards "
               "another value";
    else
      one = readIndexRecurrence(n, loop.getInits()[n], after->getArgument(n), yield->getOperand(n),
                                loop->getResult(n), reason);
    if (!one)
      return notCounting(reason + "; " + describeCarried(loop));
    out.carried.push_back(*one);
  }
  out.counter = inBody;
  out.lower = *lower;
  out.upper = *upper;
  out.increment = add.getOperation();
  return out;
}

// ---------------------------------------------------------------------------------------
// The accesses of the update.
// ---------------------------------------------------------------------------------------

/// A load or a store of the update: its memref, and its index values (the indices of a
/// memref.load or memref.store; the map and its operands of an affine one).
struct Access {
  Operation *op = nullptr;
  Value memref;
  AffineMap map; // null for memref.load / memref.store
  SmallVector<Value> operands;
};

std::optional<Access> accessOf(Operation *op) {
  Access access;
  access.op = op;
  if (auto load = dyn_cast<memref::LoadOp>(op)) {
    access.memref = load.getMemRef();
    access.operands.assign(load.getIndices().begin(), load.getIndices().end());
    return access;
  }
  if (auto store = dyn_cast<memref::StoreOp>(op)) {
    access.memref = store.getMemRef();
    access.operands.assign(store.getIndices().begin(), store.getIndices().end());
    return access;
  }
  if (auto load = dyn_cast<affine::AffineLoadOp>(op)) {
    access.memref = load.getMemRef();
    access.map = load.getAffineMap();
    access.operands.assign(load.getMapOperands().begin(), load.getMapOperands().end());
    return access;
  }
  if (auto store = dyn_cast<affine::AffineStoreOp>(op)) {
    access.memref = store.getMemRef();
    access.map = store.getAffineMap();
    access.operands.assign(store.getMapOperands().begin(), store.getMapOperands().end());
    return access;
  }
  return std::nullopt;
}

/// A tiling read as the one loop it is: `tile` steps over the tiles, and its body is one loop,
/// the window of a tile, and constants.
struct TiledLoop {
  affine::AffineForOp window;
  int64_t tiles = 0, step = 0;
  int64_t start = 0, end = 0; // the range the windows cover, each value once, in increasing order
};

/// Whether `loop` has the shape of a tile loop directly around its window: an affine.for of
/// constant bounds that runs and carries nothing, whose body is constants and one affine.for of
/// step 1 that carries nothing and whose bounds read `loop`'s counter and nothing else, a counter
/// no other operation reads:
///
///   affine.for %ii = 0 to 7 step 4 {
///     affine.for %i = max (%ii) to min (%ii + 4, 7) {
///
/// Nothing is said yet of the windows (readTiledLoop).
std::optional<affine::AffineForOp> windowOfTileLoop(affine::AffineForOp loop) {
  if (!loop || loop->getNumResults() != 0 || !loop.hasConstantLowerBound() || !loop.hasConstantUpperBound() ||
      loop.getStepAsInt() < 1 || loop.getConstantUpperBound() <= loop.getConstantLowerBound())
    return std::nullopt;
  affine::AffineForOp window;
  for (Operation &child : loop.getBody()->without_terminator()) {
    if (isa<arith::ConstantOp>(child))
      continue;
    auto inner = dyn_cast<affine::AffineForOp>(&child);
    if (!inner || window)
      return std::nullopt;
    window = inner;
  }
  if (!window || window->getNumResults() != 0 || window.getStepAsInt() != 1 ||
      (window.hasConstantLowerBound() && window.hasConstantUpperBound()))
    return std::nullopt;
  const Value counter = loop.getInductionVar();
  unsigned reads = 0;
  for (Value v : window.getLowerBoundOperands()) {
    if (v != counter)
      return std::nullopt;
    ++reads;
  }
  for (Value v : window.getUpperBoundOperands()) {
    if (v != counter)
      return std::nullopt;
    ++reads;
  }
  if (reads == 0)
    return std::nullopt;
  for (OpOperand &use : counter.getUses())
    if (use.getOwner() != window.getOperation())
      return std::nullopt;
  return window;
}

/// The windows of the tiling `tile` is the tile loop of (windowOfTileLoop), evaluated at every
/// tile: the window of a tile is from the greatest of its lower bound's results to the least of
/// its upper bound's. Each must be nonempty and begin where the one before ends: the windows
/// then cover one range, in increasing order, each value once, and the two loops together run
/// their body as one loop over that range does, in the same order. Anything else is refused in
/// `why`: a value in two tiles (an overlap), a value left out (a gap), an empty tile, more tiles
/// than `maxTiles`, arithmetic that leaves 64 bits. `name` names the window's loop.
std::optional<TiledLoop> readTiledLoop(affine::AffineForOp tile, affine::AffineForOp window, int64_t maxTiles,
                                       const std::string &name, std::string &why) {
  const int64_t tileLow = tile.getConstantLowerBound(), tileStep = tile.getStepAsInt();
  std::optional<int64_t> span = llvm::checkedSub(tile.getConstantUpperBound(), tileLow);
  std::optional<int64_t> rounded = span ? llvm::checkedAdd(*span, tileStep - 1) : std::nullopt;
  if (!rounded || *rounded / tileStep > maxTiles) {
    why = "the tile loop of " + name + " runs more times than its windows are checked";
    return std::nullopt;
  }
  const int64_t tiles = *rounded / tileStep;
  auto overTile = [&](AffineMap map, OperandRange operands) -> std::optional<SmallVector<Form, 2>> {
    SmallVector<Form, 4> counters(operands.size());
    for (Form &counter : counters)
      counter.coefficient[0] = 1;
    SmallVector<Form, 2> results;
    for (AffineExpr expr : map.getResults()) {
      std::optional<Form> form = formOfExpr(expr, counters, map.getNumDims());
      if (!form)
        return std::nullopt;
      results.push_back(*form);
    }
    if (results.empty())
      return std::nullopt;
    return results;
  };
  std::optional<SmallVector<Form, 2>> lows = overTile(window.getLowerBoundMap(), window.getLowerBoundOperands());
  std::optional<SmallVector<Form, 2>> highs = overTile(window.getUpperBoundMap(), window.getUpperBoundOperands());
  if (!lows || !highs) {
    why = "the bounds of " + name + " are no affine forms of its tile loop's counter";
    return std::nullopt;
  }
  TiledLoop out;
  out.window = window;
  out.tiles = tiles;
  out.step = tileStep;
  for (int64_t n = 0; n < tiles; ++n) {
    std::optional<int64_t> offset = llvm::checkedMul(n, tileStep);
    std::optional<int64_t> tileValue = offset ? llvm::checkedAdd(tileLow, *offset) : std::nullopt;
    std::optional<int64_t> low, high;
    bool known = tileValue.has_value();
    for (const Form &form : *lows) {
      std::optional<int64_t> value = known ? formAt(form, {*tileValue}) : std::nullopt;
      known = known && value;
      if (known)
        low = low ? std::max(*low, *value) : *value;
    }
    for (const Form &form : *highs) {
      std::optional<int64_t> value = known ? formAt(form, {*tileValue}) : std::nullopt;
      known = known && value;
      if (known)
        high = high ? std::min(*high, *value) : *value;
    }
    if (!known || !low || !high) {
      why = "the windows of " + name + " overflow 64-bit arithmetic";
      return std::nullopt;
    }
    const std::string atTile = " at the tile " + std::to_string(*tileValue);
    if (*low >= *high) {
      why = "the windows of " + name + " are not all one range: the window" + atTile + " is empty, [" +
            std::to_string(*low) + ", " + std::to_string(*high) + ")";
      return std::nullopt;
    }
    if (n > 0 && *low > out.end) {
      why = "the windows of " + name + " leave values out: the window" + atTile + " begins at " +
            std::to_string(*low) + ", and the one before ends at " + std::to_string(out.end);
      return std::nullopt;
    }
    if (n > 0 && *low < out.end) {
      why = "the windows of " + name + " overlap: the window" + atTile + " begins at " + std::to_string(*low) +
            ", and the one before ends at " + std::to_string(out.end);
      return std::nullopt;
    }
    if (n == 0)
      out.start = *low;
    out.end = *high;
  }
  return out;
}

/// Why a reading of a record did not take the nest, where a second reading may
/// (RecordReading::Batches).
struct OtherReading {
  // The nest is outside what the first reading takes in a way the second is for: the scatter-add
  // met a loop that is no loop of constant bounds and step 1 (a tiling), or the product
  // scatter-add met a pointwise record whose A and B do not share one loop.
  bool wanted = false;
};

FailureOr<RecordDrivenGemm> analyzeRecordDrivenNestAs(const NestRecordFile &file, const BoundNests &bound,
                                                      Operation *anchor, unsigned indexWidth, int64_t tableBudget,
                                                      bool allowScalarElementwise, RecordReading reading,
                                                      OtherReading &other, bool &gateRefused, std::string &why);

} // namespace

FailureOr<RecordDrivenGemm> mlir::systolic::analyzeRecordDrivenNest(const NestRecordFile &file,
                                                                    const BoundNests &bound, Operation *anchor,
                                                                    unsigned indexWidth, int64_t tableBudget,
                                                                    bool allowScalarElementwise, std::string &why) {
  // The record as every record has been read. Where that reading finds the nest outside what it
  // takes in a way the second reading is for, the record is read once more, as a batched GEMM
  // (NestRecordChecks.h, RecordReading::Batches): the gate judges the record again for that
  // reading, and every check of a batched GEMM is made of the nest. A nest neither reading
  // takes is refused with both reasons.
  OtherReading other;
  bool gateRefused = false;
  FailureOr<RecordDrivenGemm> first =
      analyzeRecordDrivenNestAs(file, bound, anchor, indexWidth, tableBudget, allowScalarElementwise,
                                RecordReading::First, other, gateRefused, why);
  if (succeeded(first) || gateRefused || !other.wanted)
    return first;
  OtherReading none;
  bool secondGateRefused = false;
  std::string again;
  FailureOr<RecordDrivenGemm> second =
      analyzeRecordDrivenNestAs(file, bound, anchor, indexWidth, tableBudget, allowScalarElementwise,
                                RecordReading::Batches, none, secondGateRefused, again);
  if (succeeded(second))
    return second;
  // The second reason without the nest's name, which the first has said.
  if (!secondGateRefused) {
    const size_t colon = again.find(": ");
    why += "; and read as a batched GEMM: " + (colon == std::string::npos ? again : again.substr(colon + 2));
  }
  return failure();
}

namespace {
FailureOr<RecordDrivenGemm> analyzeRecordDrivenNestAs(const NestRecordFile &file, const BoundNests &bound,
                                                      Operation *anchor, unsigned indexWidth, int64_t tableBudget,
                                                      bool allowScalarElementwise, RecordReading reading,
                                                      OtherReading &other, bool &gateRefused, std::string &why) {
  // ---------------------------------------------------------------------------------
  // The record by itself (Systolic/NestRecordChecks.h); for the tables, a record VERIFIED
  // but for the closed forms of its views.
  // ---------------------------------------------------------------------------------
  RecordAtNest at = checkRecordAtNest(file, bound, anchor, indexWidth, /*unmappedViews=*/true, reading);
  if (!at.usable) {
    why = at.why;
    gateRefused = true;
    return failure();
  }
  std::string prefix = at.where + ": ";
  auto refuse = [&](const llvm::Twine &text) -> FailureOr<RecordDrivenGemm> {
    if (why.empty()) {
      why = text.str();
      if (why.empty())
        why = "the record is incomplete";
    }
    why = prefix + why;
    return failure();
  };
  // A box whose extents are symbols is read by its own analysis (DynamicExtentLowering.cpp);
  // nothing below reads a level that runs to a value of the run.
  if (at.dynamicExtents)
    return refuse("the record's extents are symbols, and this reading is of constant extents");
  NestRecordFields fields{why};
  const json::Object &gemm = *at.gemm;
  const json::Object &record = *at.record;

  // ---------------------------------------------------------------------------------
  // The band: a perfect nest of affine.for, scf.for or counting scf.while loops, each with
  // constant bounds and step 1; an scf.for carries index recurrences only, an scf.while its
  // counter and index recurrences (readCountingWhile), an affine.for nothing. Between two
  // loops, integer and float constants only (an scf.for's or scf.while's bounds are often
  // defined there) and the additions that step what a loop carries; they compute nothing the
  // GEMM depends on but the bounds, the counters and the carried indices, which are read here.
  // ---------------------------------------------------------------------------------
  // What the loops of the nest carry from one iteration to the next, before the band is read,
  // since it is why such a nest is no band of the kind below. An scf.for's carried values
  // (iter_args) are index recurrences (IndexRecurrence), which the band reads as forms of its
  // counter; any other (a reduction held in a value, not in memory) is refused, as is every
  // carried value of an affine.for. An scf.while carries its counter and index recurrences;
  // otherwise it is no counting loop, and each value is said for what it is.
  std::string carried;
  anchor->walk<WalkOrder::PreOrder>([&](Operation *op) {
    if (!carried.empty() || !isa<LoopLikeOpInterface>(op))
      return;
    if (auto w = dyn_cast<scf::WhileOp>(op)) {
      if (w.getInits().size() != 1)
        readCountingWhile(w, carried);
    } else if (auto f = dyn_cast<scf::ForOp>(op)) {
      if (op->getNumResults() != 0)
        readCarriedIndices(f, carried);
    } else if (op->getNumResults() != 0) {
      carried = std::string("a loop of the nest (") + op->getName().getStringRef().str() +
                ") carries values from one iteration to the next (iter_args)";
      carried += llvm::all_of(op->getResultTypes(), [](Type type) { return type.isIntOrIndex(); })
                     ? ", and the record's lowering reads the carried indices of an scf.for or an scf.while only"
                     : ": its reduction is held in a value, not in memory, and the record's lowering takes "
                       "reductions in memory only";
    }
  });
  if (!carried.empty())
    return refuse(carried);
  struct BandLoop {
    Operation *op = nullptr;
    Value counter;
    int64_t lower = 0, upper = 0;
    // A loop that steps by more than one (RecordAtNest::stepped): the counter is
    // lower + step * y for the ordinal y, and `upper` is then lower + the number of its
    // iterations, so that upper - lower is the coordinate's extent as for a step of 1.
    int64_t step = 1;
    Block *body = nullptr;
    Operation *increment = nullptr; // scf.while: the addition whose result its after region yields
    SmallVector<IndexRecurrence, 2> carried; // the indices it carries and steps by a constant
    bool steps(Operation *child) const {
      return child == increment ||
             llvm::any_of(carried, [&](const IndexRecurrence &r) { return r.update == child; });
    }
  };
  SmallVector<BandLoop, 3> band;
  // A nest of more than three loops is still a band of three when the others each run exactly
  // once whatever the loops around them are at: the tile loop of a tiling of one tile
  // (for ii = 0; ii < 3; ii += 4), a loop written over one value (for t = 3; t < 4), the loop
  // of a tile of one row (for i = ii; i < min(ii + 1, 16)). Such a loop is no loop of the
  // band. Its body runs once per iteration of the loops around it, in their order, and its
  // counter is there the value of its lower bound: an affine form of the band's counters
  // around it, read by the formulas and the tables like an index a loop carries. That it runs
  // once is not taken from the record: its bounds are evaluated at every point of the band's
  // loops around it. Only affine.for loops, as many as the nest has loops over three, the
  // outermost that qualify; what the band then is must still be the record's levels, below.
  // A batched GEMM (the record's axis P, RecordAtNest::batched): the nest's outermost loops,
  // as many as the record has levels of P, are the batch loops. Each is an affine.for of
  // constant bounds and step 1 whose body is the next loop and constants; the band of three
  // is read from the loop inside them, and a batch loop's counter is to the band a value that
  // does not change: the forms read it as a term of its own. The lowering emits the batch
  // loops again as they are, around the GEMM of one of their iterations, so the iterations
  // of the nest run in the batch loops' order as they did.
  struct BatchLoop {
    Value counter;
    int64_t lower = 0, upper = 0, step = 1;
    int64_t trips() const { return (upper - lower + step - 1) / step; }
    int64_t last() const { return lower + step * (trips() - 1); }
  };
  SmallVector<BatchLoop, kMaxBatchLoops> batch;
  Operation *bandRoot = anchor;
  Block *innermostBody = nullptr;
  constexpr int64_t kOncePoints = int64_t(1) << 20; // the most points a once-loop is checked at
  // The tilings read as one loop each (ordered output batches), for the remark.
  struct Untiled {
    TiledLoop tiling;
    std::string what;
  };
  SmallVector<Untiled, 3> untiled;
  // The record's levels of axis P, in the levels' order. Those that are the record's outermost
  // levels (level 0, then level 1) are the nest's outermost loops, read here. One further in
  // is a batch loop among the band's loops, read in its place where the band is read: its
  // counter is to the band the same unchanging value, and the lowering emits it outermost with
  // the others. That moves it out of the loops around it. When the nest's C reads its counter in
  // a dimension of its own (checked where C's indices are read), no two of its iterations write
  // one cell, every cell's contributions are of one of its iterations, and their order among
  // themselves is what it was. Otherwise two of its iterations may write one cell (C[i + k][j]),
  // and the loop is moved only when every cell still gets its contributions in the nest's order:
  // every iteration of the nest is visited in the nest's order, and along the contributions of
  // each cell the place of the batch iteration among the emitted batch loops must never go
  // back. A batch loop may be run downward for that (its counter read as lower + last minus
  // the emitted loop's), which is tried when upward does not hold; when neither holds the nest
  // is left as it is.
  SmallVector<unsigned, kMaxBatchLoops> batchAt;
  unsigned leadingBatch = 0;
  // A coordinate of I, J or K that has one value and no loop (RecordAtNest::unitAxes): the
  // record's axis has no level. The band then has a loop less; the coordinate is put after the
  // band's loops as a loop that is not there, from 0 to 1, whose counter no index reads.
  std::array<bool, 3> unitAxis{false, false, false};
  unsigned nUnit = 0;
  if (at.unitAxes) {
    const json::Object *recordAxes = gemm.getObject("axes");
    for (unsigned a = 0; a < 3; ++a) {
      const json::Array *list = recordAxes ? recordAxes->getArray(kAxisName[a]) : nullptr;
      if (!list)
        return refuse(std::string("the record is incomplete: `gemm.axes.") + kAxisName[a] + "` is no array");
      unitAxis[a] = list->empty();
      nUnit += unitAxis[a];
    }
    // With a batch every coordinate may be without a level: the batch loops are then all the
    // nest's loops, and each of their iterations is one multiply-accumulate.
    if (nUnit == 0 || nUnit > (at.batched ? 3u : 2u))
      return refuse("the record leaves " + std::to_string(nUnit) +
                    " of its axes I, J and K without a level, and the lowering takes one or two, or with a batch "
                    "all three");
    // All three: an element-wise nest. Nothing in it is a reduction an array runs; each of its
    // iterations would be an invocation of its own, for one product. Lowering it is sound and
    // is a matter of policy, which is off unless the pass is told otherwise
    // (RecordDrivenOptions::allowScalarElementwise).
    if (nUnit == 3 && !allowScalarElementwise)
      return refuse("every loop of the nest is a batch loop and each of its iterations is one multiply-accumulate "
                    "(an element-wise nest: a GEMM of 1 x 1 x 1 per iteration), which is lowered only with "
                    "scalar-elementwise=true");
  }
  if (at.batched) {
    const json::Object *recordAxes = gemm.getObject("axes");
    const json::Array *batchLevels = recordAxes ? recordAxes->getArray("P") : nullptr;
    if (!batchLevels || batchLevels->empty() || batchLevels->size() > kMaxBatchLoops)
      return refuse("the record has " + std::to_string(batchLevels ? batchLevels->size() : 0) +
                    " batch levels, and the lowering keeps one to three batch loops");
    if (const json::Array *recordLevels = gemm.getArray("levels"))
      for (unsigned l = 0; l < recordLevels->size(); ++l) {
        const json::Object *level = (*recordLevels)[l].getAsObject();
        if (level && level->getString("axis") == std::optional<StringRef>("P"))
          batchAt.push_back(l);
      }
    if (batchAt.size() != batchLevels->size())
      return refuse("the record's axis P has " + std::to_string(batchLevels->size()) + " level(s), and " +
                    std::to_string(batchAt.size()) + " of its levels are of axis P");
    while (leadingBatch < batchAt.size() && batchAt[leadingBatch] == leadingBatch)
      ++leadingBatch;
    for (unsigned b = 0; b < leadingBatch; ++b) {
      auto loop = dyn_cast_or_null<affine::AffineForOp>(bandRoot);
      // Ordered output batches (RecordAtNest::demoted): the batch level was the outermost level
      // of a coordinate, whose loop may be a tiling. The tile loop and its window are then read
      // as the one loop they are (readTiledLoop), over the range the windows cover.
      std::optional<affine::AffineForOp> window = at.demoted && loop ? windowOfTileLoop(loop) : std::nullopt;
      std::optional<TiledLoop> tiled;
      if (window) {
        std::string reason;
        tiled = readTiledLoop(loop, *window, kOncePoints, "batch loop " + std::to_string(b) + " of the nest", reason);
        if (!tiled)
          return refuse(reason);
        untiled.push_back({*tiled, "batch loop " + std::to_string(b)});
        loop = *window;
      }
      // A step above 1 only with a record whose levels have strides (RecordAtNest::stepped).
      if (!tiled &&
          (!loop || !loop.hasConstantLowerBound() || !loop.hasConstantUpperBound() || loop.getStepAsInt() < 1 ||
           (loop.getStepAsInt() != 1 && !at.stepped) || loop->getNumResults() != 0 ||
           loop.getConstantUpperBound() <= loop.getConstantLowerBound()))
        return refuse("batch loop " + std::to_string(b) +
                      " of the nest is no affine.for of constant bounds and step 1 that runs");
      Operation *inner = nullptr;
      unsigned nested = 0, others = 0;
      for (Operation &child : loop.getBody()->without_terminator()) {
        if (isa<LoopLikeOpInterface>(child)) {
          ++nested;
          inner = &child;
        } else if (!isa<arith::ConstantOp>(child)) {
          ++others;
        }
      }
      // Every coordinate without a level: the innermost batch loop's body is the update.
      const bool innermost = nUnit == 3 && b + 1 == leadingBatch && leadingBatch == batchAt.size() && nested == 0;
      if (!innermost && (nested != 1 || others != 0))
        return refuse("batch loop " + std::to_string(b) + " of the nest holds more than the next loop and constants");
      if (tiled)
        batch.push_back({loop.getInductionVar(), tiled->start, tiled->end, 1});
      else
        batch.push_back({loop.getInductionVar(), loop.getConstantLowerBound(), loop.getConstantUpperBound(),
                         loop.getStepAsInt()});
      if (innermost)
        innermostBody = loop.getBody();
      bandRoot = inner;
    }
  }
  unsigned spare = 0;
  {
    unsigned loops = 0;
    for (Operation *op = bandRoot; op;) {
      ++loops;
      Block *block = nullptr;
      if (auto a = dyn_cast<affine::AffineForOp>(op))
        block = a.getBody();
      else if (auto f = dyn_cast<scf::ForOp>(op))
        block = f.getBody();
      else if (auto w = dyn_cast<scf::WhileOp>(op))
        block = w.getAfterBody();
      Operation *inner = nullptr;
      unsigned nested = 0;
      if (block)
        for (Operation &child : block->without_terminator())
          if (isa<LoopLikeOpInterface>(child)) {
            ++nested;
            inner = &child;
          }
      op = nested == 1 ? inner : nullptr;
    }
    // The band's loops, one per coordinate that has a level, and the batch loops among them.
    const unsigned taken = (3 - nUnit) + unsigned(batchAt.size()) - leadingBatch;
    spare = loops > taken ? loops - taken : 0;
  }
  llvm::DenseMap<Value, Form> onceForms; // the counter of each loop that runs once

  // A record that is not mapped only because an axis has more than one level
  // (RecordAtNest::splitAxes). What each further level is is read from the nest, and nothing
  // of it is taken from the record but the levels' axes and bounds, which must be the loops':
  //
  //   a loop no operation reads the counter of   repeats the GEMM: every iteration of it
  //                                              runs the same multiply-accumulates again. It
  //                                              is emitted around the tiles, outermost. That
  //                                              moves it out of the loops of I and J around
  //                                              it, which changes no cell's sum: a cell's
  //                                              contributions come in the order of the
  //                                              loops that are not of I or J, which stays.
  //                                              Inside a loop of K it is refused.
  //   two loops of one axis, both read           the two digits of one coordinate,
  //                                              y = (extent of the second) * first + second,
  //                                              when every index reads them in that
  //                                              proportion (mergeSplit, below); y then
  //                                              counts 0 .. product of the extents, each
  //                                              value once. A digit after the first may
  //                                              start anywhere and, with a record whose
  //                                              levels have strides, step by more than one:
  //                                              its ordinal is (counter - lower) / step.
  //   a loop that steps by more than one whose   the tile loop of a tiling (RecordAtNest::
  //   counter only the bounds of one window      stepped): for ii = 0; ii < 10; ii += 4, then
  //   read                                       for i = ii; i < min(ii + 4, 10). The window's
  //                                              bounds and the record's (level_bounds, over
  //                                              the tile's level) must give the same window
  //                                              at every tile, and the nest's are evaluated
  //                                              at every tile: each window nonempty, each
  //                                              beginning where the one before ends. They then
  //                                              cover one range in increasing order, each
  //                                              value once, and the window's counter is the
  //                                              coordinate over that range; a value left out
  //                                              or in two tiles is refused.
  //
  // The band is then the three coordinates, in the order I, J, K. A coordinate all of whose
  // loops repeat the GEMM (no index reads any of them: y[i] += M[i][j] * x[j] under two loops
  // that repeat it, the record putting J on one) has one value, and is a loop that is not
  // there, from 0 to 1. Only affine.for loops in a perfect nest, of constant bounds or a tile's
  // window; no batch, no carried index, no gather.
  bool split = false;
  // Per coordinate: the extents of its digits after the first (empty: one loop).
  std::array<SmallVector<int64_t, 3>, 3> digitExtent;
  // Per level of the record, what its value is in the nest's loops: a digit of a coordinate
  // (axis, digit, times 1), or for a level whose value is a coordinate over two loops (its
  // bounds move with an outer level: 4 * i0 <= I < 4 * i0 + 4) the outer digit times the
  // window and the level's own loop times 1. Empty: a loop that repeats the GEMM.
  struct LevelPart {
    unsigned axis = 0, digit = 0;
    int64_t times = 1;
  };
  SmallVector<SmallVector<LevelPart, 2>, 8> levelParts;
  // Per level of the record: what its value adds to its parts, a digit's lower bound (its
  // counter is lower + step * ordinal; `times` is then the step).
  SmallVector<int64_t, 8> levelPlus;
  // Per coordinate whose loop is a tile's window: the tile loop's position (-1: none), its
  // tiles, its step, and the range [start, end) the windows cover.
  struct Tiling {
    int tile = -1;
    int64_t tiles = 0, step = 0, start = 0, end = 0;
  };
  std::array<Tiling, 3> tiling;
  SmallVector<std::pair<int64_t, int64_t>, 2> repeats; // the bounds of the loops that repeat
  llvm::DenseMap<Value, Form> minorForms;
  if (at.splitAxes) {
    static const char *const axisText[] = {"I", "J", "K"};
    // What each loop of the nest is, read from the loop before the record is: of constant
    // bounds and step 1; with a record whose levels have strides (RecordAtNest::stepped), of
    // constant bounds and a larger step (a digit that steps, or the tile loop of a tiling), or
    // a tile's window: step 1, and bounds whose every operand is the counter of one loop around
    // it that steps by more than one (for i = ii; i < min(ii + 4, 10)).
    enum class Shape { Plain, Strided, Window };
    SmallVector<affine::AffineForOp, 6> chain;
    SmallVector<Shape, 6> shape;
    SmallVector<int, 6> tileOf; // per loop: for a window, the position of its tile loop; else -1
    for (Operation *op = bandRoot; op;) {
      auto loop = dyn_cast<affine::AffineForOp>(op);
      std::optional<Shape> kind;
      int tile = -1;
      if (loop && loop->getNumResults() == 0) {
        const int64_t step = loop.getStepAsInt();
        if (loop.hasConstantLowerBound() && loop.hasConstantUpperBound()) {
          if (loop.getConstantUpperBound() > loop.getConstantLowerBound() && (step == 1 || at.stepped))
            kind = step == 1 ? Shape::Plain : Shape::Strided;
        } else if (at.stepped && step == 1) {
          bool one = true;
          auto readsTile = [&](OperandRange operands) {
            for (Value v : operands) {
              int found = -1;
              for (unsigned q = 0; q < chain.size(); ++q)
                if (chain[q].getInductionVar() == v)
                  found = int(q);
              if (found < 0 || shape[found] != Shape::Strided || (tile >= 0 && found != tile))
                one = false;
              else
                tile = found;
            }
          };
          readsTile(loop.getLowerBoundOperands());
          readsTile(loop.getUpperBoundOperands());
          if (one && tile >= 0)
            kind = Shape::Window;
        }
      }
      if (!kind)
        return refuse(at.stepped ? "a coordinate of the record has more than one level, and a loop of the nest is no "
                                   "affine.for of constant bounds that runs, nor a tile's window (step 1, bounds "
                                   "that read the counter of one loop around it that steps by more than one)"
                                 : "a coordinate of the record has more than one level, and a loop of the nest is no "
                                   "affine.for of constant bounds and step 1 that runs");
      chain.push_back(loop);
      shape.push_back(*kind);
      tileOf.push_back(*kind == Shape::Window ? tile : -1);
      Operation *inner = nullptr;
      unsigned nested = 0, others = 0;
      for (Operation &child : loop.getBody()->without_terminator()) {
        if (isa<LoopLikeOpInterface>(child)) {
          ++nested;
          inner = &child;
        } else if (!isa<arith::ConstantOp>(child)) {
          ++others;
        }
      }
      if (nested > 1 || (nested == 1 && others != 0))
        return refuse("the nest is no perfect band: a loop's body holds more than the next loop and constants");
      op = nested == 1 ? inner : nullptr;
    }
    innermostBody = chain.back().getBody();
    // The values a loop of constant bounds takes, as many as it runs: ceil((upper - lower) / step).
    auto tripsOf = [](int64_t low, int64_t high, int64_t step) -> std::optional<int64_t> {
      std::optional<int64_t> span = llvm::checkedSub(high, low);
      std::optional<int64_t> rounded = span ? llvm::checkedAdd(*span, step - 1) : std::nullopt;
      if (!rounded || step < 1 || *span <= 0)
        return std::nullopt;
      return *rounded / step;
    };
    // A loop that steps by more than one is the tile loop of the one window whose bounds read
    // its counter, when nothing else reads it; with no window, a digit (or a loop that repeats).
    SmallVector<int, 6> tileWindow(chain.size(), -1); // per tile loop: the position of its window
    for (unsigned w = 0; w < chain.size(); ++w) {
      if (shape[w] != Shape::Window)
        continue;
      const unsigned q = tileOf[w];
      if (tileWindow[q] >= 0)
        return refuse("loop " + std::to_string(q) + " of the nest bounds the windows of loops " +
                      std::to_string(tileWindow[q]) + " and " + std::to_string(w) +
                      ", and a tile loop bounds the window of one loop");
      tileWindow[q] = int(w);
    }
    for (unsigned q = 0; q < chain.size(); ++q)
      if (tileWindow[q] >= 0)
        for (OpOperand &use : chain[q].getInductionVar().getUses())
          if (use.getOwner() != chain[tileWindow[q]].getOperation())
            return refuse("the counter of loop " + std::to_string(q) + " of the nest bounds the window of loop " +
                          std::to_string(tileWindow[q]) + " and is read elsewhere too");
    // A window's bounds as forms of its tile loop's counter (every operand is that counter):
    // the greatest of the lower bound map's results and the least of the upper's.
    auto overTile = [&](AffineMap map, OperandRange operands) -> std::optional<SmallVector<Form, 2>> {
      SmallVector<Form, 4> counters(operands.size());
      for (Form &counter : counters)
        counter.coefficient[0] = 1;
      SmallVector<Form, 2> results;
      for (AffineExpr expr : map.getResults()) {
        std::optional<Form> form = formOfExpr(expr, counters, map.getNumDims());
        if (!form)
          return std::nullopt;
        results.push_back(*form);
      }
      if (results.empty())
        return std::nullopt;
      return results;
    };
    const json::Array *recordLevels = gemm.getArray("levels");
    if (!recordLevels || recordLevels->size() != chain.size())
      return refuse("the record has " + std::to_string(recordLevels ? recordLevels->size() : 0) +
                    " levels, and the nest " + std::to_string(chain.size()) + " loops");
    const json::Array *recordExtents = gemm.getArray("parametric_extents");
    // The window of a level whose bounds move with an outer level, from the record's
    // level_bounds: (outer level, coefficient, width), or nothing.
    auto windowOf = [&](unsigned l) -> std::optional<std::array<int64_t, 3>> {
      if (!recordExtents)
        return std::nullopt;
      for (const json::Value &value : *recordExtents) {
        const json::Object *extent = value.getAsObject();
        if (!extent || extent->getInteger("level") != std::optional<int64_t>(l))
          continue;
        const json::Object *bounds = extent->getObject("level_bounds");
        const json::Object *low = bounds ? bounds->getObject("lower") : nullptr;
        const json::Object *high = bounds ? bounds->getObject("upper") : nullptr;
        const json::Array *lowLevels = low ? low->getArray("levels") : nullptr;
        const json::Array *highLevels = high ? high->getArray("levels") : nullptr;
        std::optional<int64_t> lowConstant = low ? low->getInteger("constant") : std::nullopt;
        std::optional<int64_t> highConstant = high ? high->getInteger("constant") : std::nullopt;
        if (!lowLevels || !highLevels || lowLevels->size() != 1 || highLevels->size() != 1 || !lowConstant ||
            !highConstant || *lowConstant != 0)
          return std::nullopt;
        const json::Object *lowTerm = (*lowLevels)[0].getAsObject(), *highTerm = (*highLevels)[0].getAsObject();
        std::optional<int64_t> q = lowTerm ? lowTerm->getInteger("level") : std::nullopt;
        std::optional<int64_t> c = lowTerm ? lowTerm->getInteger("coefficient") : std::nullopt;
        if (!q || !c || !highTerm || highTerm->getInteger("level") != q || highTerm->getInteger("coefficient") != c)
          return std::nullopt;
        return std::array<int64_t, 3>{*q, *c, *highConstant};
      }
      return std::nullopt;
    };
    // The bounds the record gives the window of a tile, level l, from its level_bounds: per
    // side, (constant, coefficient of the tile's level q) of each form, the greatest of them
    // below ({"max": [...]}, or one form) and the least above ({"min": [...]}, or one form).
    // Nothing when they are missing or a form reads a level other than q.
    using SideForms = SmallVector<std::pair<int64_t, int64_t>, 2>;
    auto tileBoundsOf = [&](unsigned l, unsigned q) -> std::optional<std::array<SideForms, 2>> {
      if (!recordExtents)
        return std::nullopt;
      for (const json::Value &value : *recordExtents) {
        const json::Object *extent = value.getAsObject();
        if (!extent || extent->getInteger("level") != std::optional<int64_t>(l))
          continue;
        const json::Object *bounds = extent->getObject("level_bounds");
        if (!bounds)
          return std::nullopt;
        std::array<SideForms, 2> out;
        for (unsigned s = 0; s < 2; ++s) {
          const json::Object *side = bounds->getObject(s == 0 ? "lower" : "upper");
          if (!side)
            return std::nullopt;
          SmallVector<const json::Object *, 2> forms;
          if (const json::Array *list = side->getArray(s == 0 ? "max" : "min")) {
            for (const json::Value &one : *list)
              forms.push_back(one.getAsObject());
          } else {
            forms.push_back(side);
          }
          for (const json::Object *form : forms) {
            std::optional<int64_t> constant = form ? form->getInteger("constant") : std::nullopt;
            const json::Array *terms = form ? form->getArray("levels") : nullptr;
            if (!constant || !terms)
              return std::nullopt;
            int64_t coefficient = 0;
            for (const json::Value &one : *terms) {
              const json::Object *term = one.getAsObject();
              std::optional<int64_t> outer = term ? term->getInteger("level") : std::nullopt;
              std::optional<int64_t> by = term ? term->getInteger("coefficient") : std::nullopt;
              std::optional<int64_t> sum = by ? llvm::checkedAdd(coefficient, *by) : std::nullopt;
              if (!outer || *outer != int64_t(q) || !sum)
                return std::nullopt;
              coefficient = *sum;
            }
            out[s].push_back({*constant, coefficient});
          }
          if (out[s].empty())
            return std::nullopt;
        }
        return out;
      }
      return std::nullopt;
    };
    std::array<SmallVector<unsigned, 4>, 3> read; // per axis: its loops that an operation reads
    SmallVector<int, 8> axisOf;                    // per level: its axis; -1 repeats the GEMM; -2 a tile loop
    SmallVector<int, 8> levelAxis(chain.size(), -1); // per level: the record's axis
    SmallVector<std::optional<std::array<int64_t, 3>>, 8> window(chain.size());
    bool repeatsInsideK = false, sawK = false;
    for (unsigned l = 0; l < chain.size(); ++l) {
      const json::Object *level = (*recordLevels)[l].getAsObject();
      std::optional<StringRef> axis = level ? level->getString("axis") : std::nullopt;
      std::optional<bool> descending = level ? level->getBoolean("descending") : std::nullopt;
      std::optional<int64_t> lo = level ? level->getInteger("lower") : std::nullopt;
      std::optional<int64_t> hi = level ? level->getInteger("upper") : std::nullopt;
      const int64_t stride = level ? level->getInteger("stride").value_or(1) : 1;
      unsigned a = 0;
      while (axis && a < 3 && *axis != axisText[a])
        ++a;
      const int64_t step = chain[l].getStepAsInt();
      // The level's stride is the loop's step.
      if (axis && a < 3 && stride != step)
        return refuse("level " + std::to_string(l) + " of the record has the stride " + std::to_string(stride) +
                      ", and loop " + std::to_string(l) + " of the nest steps by " + std::to_string(step));
      bool same = axis && a < 3 && descending && !*descending;
      if (shape[l] == Shape::Plain) {
        const int64_t loopLow = chain[l].getConstantLowerBound(), loopHigh = chain[l].getConstantUpperBound();
        if (same && lo && hi) {
          same = *lo == loopLow && *hi == loopHigh;
        } else if (same) {
          // No constant bounds: the level's value is a coordinate over an outer loop and this
          // one, in a window as wide as this loop runs, which starts at that width times the
          // outer level. Anything else is no level of this nest.
          window[l] = windowOf(l);
          same = window[l] && loopLow == 0 && (*window[l])[2] == loopHigh && (*window[l])[1] == loopHigh &&
                 (*window[l])[0] >= 0 && (*window[l])[0] < (int64_t)l;
        }
      } else if (shape[l] == Shape::Strided) {
        // The level and the loop take the same values: the same first one, as many, by the
        // same stride.
        const int64_t loopLow = chain[l].getConstantLowerBound(), loopHigh = chain[l].getConstantUpperBound();
        std::optional<int64_t> levelValues = lo && hi ? tripsOf(*lo, *hi, stride) : std::nullopt;
        same = same && lo && *lo == loopLow && levelValues && levelValues == tripsOf(loopLow, loopHigh, step);
      } else {
        // A tile's window: the record's bounds over the tile's level and the loop's over the tile
        // loop's counter give the same window at every value the tile loop takes. (Forms may
        // differ where the tiles never go: min(ii + 4, 12) is ii + 4 at 0, 4 and 8.)
        same = same && !(lo && hi);
        std::optional<std::array<SideForms, 2>> theirs = same ? tileBoundsOf(l, tileOf[l]) : std::nullopt;
        std::optional<SmallVector<Form, 2>> lows = overTile(chain[l].getLowerBoundMap(), chain[l].getLowerBoundOperands());
        std::optional<SmallVector<Form, 2>> highs =
            overTile(chain[l].getUpperBoundMap(), chain[l].getUpperBoundOperands());
        affine::AffineForOp tileLoop = chain[tileOf[l]];
        const int64_t tileLow = tileLoop.getConstantLowerBound(), tileStep = tileLoop.getStepAsInt();
        std::optional<int64_t> tiles = tripsOf(tileLow, tileLoop.getConstantUpperBound(), tileStep);
        same = same && theirs && lows && highs && tiles && *tiles <= kOncePoints;
        // The greatest (s = 0) or the least (s = 1) of a side's forms at the tile value v.
        auto recordAt = [&](unsigned s, int64_t v) -> std::optional<int64_t> {
          std::optional<int64_t> out;
          for (const auto &[constant, coefficient] : (*theirs)[s]) {
            std::optional<int64_t> term = llvm::checkedMul(coefficient, v);
            std::optional<int64_t> value = term ? llvm::checkedAdd(constant, *term) : std::nullopt;
            if (!value)
              return std::nullopt;
            out = !out ? *value : s == 0 ? std::max(*out, *value) : std::min(*out, *value);
          }
          return out;
        };
        auto nestAt = [&](unsigned s, int64_t v) -> std::optional<int64_t> {
          std::optional<int64_t> out;
          for (const Form &form : s == 0 ? *lows : *highs) {
            std::optional<int64_t> value = formAt(form, {v});
            if (!value)
              return std::nullopt;
            out = !out ? *value : s == 0 ? std::max(*out, *value) : std::min(*out, *value);
          }
          return out;
        };
        for (int64_t n = 0; same && n < *tiles; ++n) {
          std::optional<int64_t> offset = llvm::checkedMul(n, tileStep);
          std::optional<int64_t> v = offset ? llvm::checkedAdd(tileLow, *offset) : std::nullopt;
          for (unsigned s = 0; s < 2 && same; ++s) {
            std::optional<int64_t> record = v ? recordAt(s, *v) : std::nullopt;
            std::optional<int64_t> nest = v ? nestAt(s, *v) : std::nullopt;
            same = record && nest && *record == *nest;
          }
        }
      }
      if (!same)
        return refuse("level " + std::to_string(l) + " of the record is not loop " + std::to_string(l) +
                      " of the nest: axis, direction or bounds differ");
      levelAxis[l] = int(a);
      if (shape[l] == Shape::Strided && tileWindow[l] >= 0) {
        // A tile loop: no operation reads its counter, which only bounds its window; the
        // windows of its tiles are the coordinate (below). A tile loop of K is a loop of K: a
        // loop that repeats the GEMM inside it is refused, as inside any loop of K.
        sawK = sawK || a == 2;
        axisOf.push_back(-2);
        continue;
      }
      if (chain[l].getInductionVar().use_empty()) {
        // No operation reads its counter: it repeats what is inside it.
        if (window[l])
          return refuse("level " + std::to_string(l) + " of the record moves with an outer level, and no operation "
                        "reads loop " + std::to_string(l) + " of the nest");
        if (shape[l] != Shape::Plain)
          return refuse("loop " + std::to_string(l) + " of the nest repeats the GEMM and steps by more than one");
        axisOf.push_back(-1);
        repeats.push_back({chain[l].getConstantLowerBound(), chain[l].getConstantUpperBound()});
        repeatsInsideK = repeatsInsideK || sawK;
        continue;
      }
      sawK = sawK || a == 2;
      axisOf.push_back(a);
      read[a].push_back(l);
    }
    // The windows of a tiling, one per iteration of its tile loop, evaluated from the nest at
    // every tile: each nonempty and each beginning where the one before ends. They then cover
    // one range, in increasing order, each value once, which is the coordinate's range: the
    // tile loop is no loop of the band, and its window's counter is the coordinate. Anything
    // else (a value left out, a value in two tiles, an empty tile) is refused.
    for (unsigned w = 0; w < chain.size(); ++w) {
      if (shape[w] != Shape::Window)
        continue;
      const unsigned q = tileOf[w];
      if (levelAxis[q] != levelAxis[w])
        return refuse("level " + std::to_string(q) + " of the record, the tile loop of the window of loop " +
                      std::to_string(w) + ", is of another axis than the window's level");
      affine::AffineForOp tileLoop = chain[q], windowLoop = chain[w];
      const int64_t tileLow = tileLoop.getConstantLowerBound(), tileStep = tileLoop.getStepAsInt();
      std::optional<int64_t> tiles = tripsOf(tileLow, tileLoop.getConstantUpperBound(), tileStep);
      if (!tiles || *tiles > kOncePoints)
        return refuse("tile loop " + std::to_string(q) + " of the nest runs more times than its windows are checked");
      std::optional<SmallVector<Form, 2>> lows = overTile(windowLoop.getLowerBoundMap(), windowLoop.getLowerBoundOperands());
      std::optional<SmallVector<Form, 2>> highs =
          overTile(windowLoop.getUpperBoundMap(), windowLoop.getUpperBoundOperands());
      if (!lows || !highs)
        return refuse("the bounds of loop " + std::to_string(w) + " of the nest are no affine forms of its tile loop's "
                      "counter");
      const std::string where = "the windows of loop " + std::to_string(w) + " of the nest";
      int64_t start = 0, end = 0;
      for (int64_t n = 0; n < *tiles; ++n) {
        std::optional<int64_t> offset = llvm::checkedMul(n, tileStep);
        std::optional<int64_t> tileValue = offset ? llvm::checkedAdd(tileLow, *offset) : std::nullopt;
        std::optional<int64_t> low, high;
        bool known = tileValue.has_value();
        for (const Form &form : *lows) {
          std::optional<int64_t> value = known ? formAt(form, {*tileValue}) : std::nullopt;
          known = known && value;
          if (known)
            low = low ? std::max(*low, *value) : *value;
        }
        for (const Form &form : *highs) {
          std::optional<int64_t> value = known ? formAt(form, {*tileValue}) : std::nullopt;
          known = known && value;
          if (known)
            high = high ? std::min(*high, *value) : *value;
        }
        if (!known || !low || !high)
          return refuse(where + " overflow 64-bit arithmetic");
        const std::string atTile = " at the tile " + std::to_string(*tileValue) + " of loop " + std::to_string(q);
        if (*low >= *high)
          return refuse(where + " are not all one range: the window" + atTile + " is empty, [" + std::to_string(*low) +
                        ", " + std::to_string(*high) + ")");
        if (n > 0 && *low > end)
          return refuse(where + " leave values out: the window" + atTile + " begins at " + std::to_string(*low) +
                        ", and the one before ends at " + std::to_string(end));
        if (n > 0 && *low < end)
          return refuse(where + " overlap: the window" + atTile + " begins at " + std::to_string(*low) +
                        ", and the one before ends at " + std::to_string(end));
        if (n == 0)
          start = *low;
        end = *high;
      }
      tiling[levelAxis[w]] = {int(q), *tiles, tileStep, start, end};
    }
    if (repeatsInsideK)
      return refuse("a loop that repeats the GEMM is inside a loop of K, and moving it out would change the order of "
                    "each cell's sum");
    if (at.outputsMayRepeat && repeats.empty())
      return refuse("the record does not prove that no two logical outputs share a cell of C, and no loop of the "
                    "nest repeats the GEMM to explain it");
    if (repeats.size() > 2)
      return refuse("the nest has " + std::to_string(repeats.size()) +
                    " loops that repeat the GEMM, and the lowering keeps one or two");
    // The digit of each loop that is read: its place among its axis's loops, in the nest's
    // order (the first is the most significant, which mergeSplit then checks of every index).
    // A digit after the first counts its ordinal (counter - lower) / step: its counter is
    // lower + step * ordinal, which is the form the indices and the record's views are read
    // with. The first loop of a coordinate over several loops counts from 0 by 1.
    SmallVector<unsigned, 8> digitOf(chain.size(), 0);
    SmallVector<int64_t, 8> levelTimes(chain.size(), 1);
    levelPlus.assign(chain.size(), 0);
    for (unsigned a = 0; a < 3; ++a) {
      if (read[a].empty()) {
        // No index reads a loop of the coordinate: its loops repeat the GEMM (above), and the
        // coordinate has one value. As for a record whose axis has no level, a loop that is not
        // there, from 0 to 1.
        BandLoop none;
        none.lower = 0;
        none.upper = 1;
        band.push_back(none);
        unitAxis[a] = true;
        continue;
      }
      if (read[a].size() > 4)
        return refuse(std::string("the record's axis ") + axisText[a] + " is on " + std::to_string(read[a].size()) +
                      " loops whose counters are read, and a coordinate is counted over four loops at most");
      const unsigned head = read[a][0];
      affine::AffineForOp first = chain[head];
      BandLoop loop;
      loop.op = first.getOperation();
      loop.counter = first.getInductionVar();
      loop.body = first.getBody();
      if (shape[head] == Shape::Window) {
        // A tiling: the coordinate is the window's counter, over the range the windows cover.
        if (read[a].size() != 1)
          return refuse(std::string("the coordinate ") + axisText[a] +
                        " is a tile's window and further loops, and the lowering takes a tile's window alone");
        loop.lower = tiling[a].start;
        loop.upper = tiling[a].end;
        band.push_back(loop);
        continue;
      }
      loop.lower = first.getConstantLowerBound();
      loop.upper = first.getConstantUpperBound();
      if (shape[head] == Shape::Strided) {
        // A coordinate on one loop that steps: as the band's loops that step (lower + step * y).
        std::optional<int64_t> trips = tripsOf(loop.lower, loop.upper, first.getStepAsInt());
        std::optional<int64_t> top = trips ? llvm::checkedAdd(loop.lower, *trips) : std::nullopt;
        if (read[a].size() != 1 || !top)
          return refuse(std::string("the first loop of ") + axisText[a] +
                        " steps by more than one, and a coordinate over several loops is counted from a first loop "
                        "of step 1");
        loop.step = first.getStepAsInt();
        loop.upper = *top;
      }
      for (unsigned t = 1; t < read[a].size(); ++t) {
        const unsigned d = read[a][t];
        affine::AffineForOp digit = chain[d];
        if (first.getConstantLowerBound() != 0)
          return refuse(std::string("the first loop of ") + axisText[a] + " does not count from 0");
        if (shape[d] == Shape::Window)
          return refuse(std::string("a tile's window is a further loop of ") + axisText[a] +
                        ", and the lowering takes a tile's window alone");
        const int64_t digitLow = digit.getConstantLowerBound(), digitStep = digit.getStepAsInt();
        std::optional<int64_t> extentOfDigit = tripsOf(digitLow, digit.getConstantUpperBound(), digitStep);
        std::optional<int64_t> product = extentOfDigit ? llvm::checkedMul(loop.upper, *extentOfDigit) : std::nullopt;
        if (!product)
          return refuse(std::string("the extent of ") + axisText[a] + " overflows 64-bit arithmetic");
        digitExtent[a].push_back(*extentOfDigit);
        loop.upper = *product;
        digitOf[d] = t;
        Form &counter = minorForms[digit.getInductionVar()];
        counter.minor[a][t - 1] = digitStep;
        counter.constant = digitLow;
        levelTimes[d] = digitStep;
        levelPlus[d] = digitLow;
      }
      band.push_back(loop);
    }
    // What each level of the record is in the nest's loops.
    for (unsigned l = 0; l < chain.size(); ++l) {
      SmallVector<LevelPart, 2> parts;
      if (axisOf[l] >= 0) {
        if (window[l]) {
          const unsigned q = (*window[l])[0];
          if (axisOf[q] != axisOf[l] || window[q] || levelTimes[q] != 1 || levelPlus[q] != 0)
            return refuse("level " + std::to_string(l) + " of the record moves with level " + std::to_string(q) +
                          ", which is no plain loop of the same coordinate");
          parts.push_back({unsigned(axisOf[l]), digitOf[q], (*window[l])[1]});
        }
        parts.push_back({unsigned(axisOf[l]), digitOf[l], levelTimes[l]});
      }
      levelParts.push_back(std::move(parts));
    }
    split = true;
  }
  // The two digits of a coordinate read as the coordinate: every form must read the first loop
  // (extent of the second) times as much as the second. False when one does not.
  auto mergeSplit = [&](Form &form) -> bool {
    for (unsigned a = 0; a < 3; ++a) {
      const size_t digits = digitExtent[a].size(); // after the first
      for (unsigned t = digits; t < 3; ++t)
        if (form.minor[a][t] != 0)
          return false;
      if (digits == 0)
        continue;
      // The least significant digit's coefficient is the coordinate's; every other digit is
      // read that many times the product of the extents of the digits after it.
      const int64_t unit = form.minor[a][digits - 1];
      std::optional<int64_t> weight = int64_t(1);
      for (int t = int(digits) - 1; t >= 0 && weight; --t) {
        weight = llvm::checkedMul(*weight, digitExtent[a][t]);
        std::optional<int64_t> wanted = weight ? llvm::checkedMul(unit, *weight) : std::nullopt;
        const int64_t have = t == 0 ? form.coefficient[a] : form.minor[a][t - 1];
        if (!wanted || have != *wanted)
          return false;
      }
      form.coefficient[a] = unit;
      form.minor[a] = {0, 0, 0};
    }
    return true;
  };
  for (Operation *op = bandRoot; !split && op;) {
    // A batch loop among the band's loops: the record's next level, counting the batch loops
    // and the band's loops read so far, is of axis P. As a batch loop that is outermost: an
    // affine.for of constant bounds that runs, whose body is the next loop and constants, or,
    // innermost, the update.
    if (batch.size() < batchAt.size() && batchAt[batch.size()] == batch.size() + band.size()) {
      const unsigned b = batch.size();
      auto loop = dyn_cast<affine::AffineForOp>(op);
      if (!loop || !loop.hasConstantLowerBound() || !loop.hasConstantUpperBound() || loop.getStepAsInt() < 1 ||
          (loop.getStepAsInt() != 1 && !at.stepped) || loop->getNumResults() != 0 ||
          loop.getConstantUpperBound() <= loop.getConstantLowerBound())
        return refuse("batch loop " + std::to_string(b) +
                      " of the nest is no affine.for of constant bounds and step 1 that runs");
      batch.push_back({loop.getInductionVar(), loop.getConstantLowerBound(), loop.getConstantUpperBound(),
                       loop.getStepAsInt()});
      innermostBody = loop.getBody();
      Operation *inner = nullptr;
      unsigned nested = 0, others = 0;
      for (Operation &child : loop.getBody()->without_terminator()) {
        if (isa<LoopLikeOpInterface>(child)) {
          ++nested;
          inner = &child;
        } else if (!isa<arith::ConstantOp>(child)) {
          ++others;
        }
      }
      if (nested == 0)
        break; // the innermost loop: its body is read below
      if (nested > 1 || others != 0)
        return refuse("batch loop " + std::to_string(b) + " of the nest holds more than the next loop and constants");
      op = inner;
      continue;
    }
    BandLoop loop;
    loop.op = op;
    bool once = false;
    // Ordered output batches (RecordAtNest::demoted): a tiling among the band's loops, the tile
    // loop directly around its window, is the one loop the two are together, over the range
    // the windows cover (readTiledLoop). The window's counter is the band's, as the indices
    // read it; nothing else reads the tile loop's.
    std::optional<affine::AffineForOp> window;
    if (at.demoted)
      if (auto tileLoop = dyn_cast<affine::AffineForOp>(op))
        window = windowOfTileLoop(tileLoop);
    if (window) {
      const std::string name = "loop " + std::to_string(band.size()) + " of the band";
      std::string reason;
      std::optional<TiledLoop> tiled =
          readTiledLoop(cast<affine::AffineForOp>(op), *window, kOncePoints, name + " of the nest", reason);
      if (!tiled)
        return refuse(reason);
      untiled.push_back({*tiled, name});
      loop.op = window->getOperation();
      loop.counter = window->getInductionVar();
      loop.lower = tiled->start;
      loop.upper = tiled->end;
      loop.body = window->getBody();
      if (spare > 0)
        --spare;
    } else if (auto a = dyn_cast<affine::AffineForOp>(op)) {
      // With a record whose levels have strides, a loop of constant bounds that steps by more
      // than one is a loop of the band: its iterations are read here, from the loop.
      const bool strided = at.stepped && a.hasConstantLowerBound() && a.hasConstantUpperBound() &&
                           a.getStepAsInt() > 1 && a.getConstantUpperBound() > a.getConstantLowerBound();
      const bool plain = (a.hasConstantLowerBound() && a.hasConstantUpperBound() && a.getStepAsInt() == 1) || strided;
      loop.counter = a.getInductionVar();
      loop.body = a.getBody();
      if (plain) {
        loop.lower = a.getConstantLowerBound();
        loop.upper = a.getConstantUpperBound();
      }
      if (strided) {
        if (spare > 0)
          return refuse("a loop of the nest steps by more than one, and the nest has more than three loops");
        loop.step = a.getStepAsInt();
        loop.upper = loop.lower + (a.getConstantUpperBound() - loop.lower + loop.step - 1) / loop.step;
      }
      if (!plain || (spare > 0 && loop.upper - loop.lower == 1)) {
        // The bounds as forms of the band's counters so far and of the once-loops' counters:
        // the lower bound the greatest of its map's results, the upper the least.
        auto boundForms = [&](AffineMap map, auto operandRange) -> std::optional<SmallVector<Form, 2>> {
          SmallVector<Form, 4> operands;
          for (Value v : operandRange) {
            Form form;
            bool known = false;
            if (auto found = onceForms.find(v); found != onceForms.end()) {
              form = found->second;
              known = true;
            }
            for (unsigned p = 0; p < band.size() && !known; ++p)
              if (v == band[p].counter) {
                form.coefficient[p] = 1;
                known = true;
              }
            if (!known)
              return std::nullopt;
            operands.push_back(form);
          }
          SmallVector<Form, 2> results;
          for (AffineExpr expr : map.getResults()) {
            std::optional<Form> form = formOfExpr(expr, operands, map.getNumDims());
            if (!form)
              return std::nullopt;
            results.push_back(*form);
          }
          return results;
        };
        std::optional<SmallVector<Form, 2>> lows = boundForms(a.getLowerBoundMap(), a.getLowerBoundOperands());
        std::optional<SmallVector<Form, 2>> highs = boundForms(a.getUpperBoundMap(), a.getUpperBoundOperands());
        const int64_t step = a.getStepAsInt();
        if (!lows || !highs || lows->empty() || highs->empty() || step < 1) {
          // What the scatter-add does not read may be a tiling, which ordered output batches read.
          other.wanted = at.outputMayCollide;
          return refuse("a loop of the nest has no constant bounds, a step other than 1, or results");
        }
        // Whether it runs exactly once at every point of the band's loops around it.
        if (spare > 0 && lows->size() == 1) {
          int64_t points = 1;
          for (const BandLoop &outer : band)
            points = points > kOncePoints ? points : points * (outer.upper - outer.lower);
          once = points <= kOncePoints;
          SmallVector<int64_t, 3> point(band.size(), 0);
          std::function<void(unsigned)> visit = [&](unsigned depth) {
            if (!once)
              return;
            if (depth < band.size()) {
              for (point[depth] = band[depth].lower; point[depth] < band[depth].upper && once; ++point[depth])
                visit(depth + 1);
              return;
            }
            std::optional<int64_t> low = formAt((*lows)[0], point);
            std::optional<int64_t> high;
            for (const Form &form : *highs) {
              std::optional<int64_t> value = formAt(form, point);
              if (!value) {
                once = false;
                return;
              }
              high = high ? std::min(*high, *value) : *value;
            }
            // One iteration: the lower bound is below the upper, and a step from it is not.
            std::optional<int64_t> next = low ? llvm::checkedAdd(*low, step) : std::nullopt;
            once = low && high && next && *low < *high && *next >= *high;
          };
          visit(0);
        }
        if (once) {
          onceForms[loop.counter] = (*lows)[0];
          --spare;
        } else if (!plain) {
          // A loop of the band whose bounds are constants once the once-loops are what they are.
          bool constant = step == 1;
          for (const SmallVector<Form, 2> *forms : {&*lows, &*highs})
            for (const Form &form : *forms)
              constant = constant && form.isConstant();
          if (!constant) {
            other.wanted = at.outputMayCollide;
            return refuse("a loop of the nest has no constant bounds, a step other than 1, or results");
          }
          loop.lower = (*lows)[0].constant;
          for (const Form &form : *lows)
            loop.lower = std::max(loop.lower, form.constant);
          loop.upper = (*highs)[0].constant;
          for (const Form &form : *highs)
            loop.upper = std::min(loop.upper, form.constant);
        }
      }
    } else if (auto f = dyn_cast<scf::ForOp>(op)) {
      std::optional<int64_t> lo = getConstantIntValue(f.getLowerBound());
      std::optional<int64_t> hi = getConstantIntValue(f.getUpperBound());
      if (!lo || !hi)
        return refuse("a loop of the nest has a bound that is no constant: the scf.for's bounds are known only "
                      "at run time");
      std::optional<int64_t> step = getConstantIntValue(f.getStep());
      if (!step || *step != 1)
        return refuse("a loop of the nest has a step other than 1");
      if (f.getUnsignedCmp() && (*lo < 0 || *hi < 0))
        return refuse("a loop of the nest compares its bounds unsigned, and a bound is negative");
      loop.counter = f.getInductionVar();
      loop.lower = *lo;
      loop.upper = *hi;
      loop.body = f.getBody();
      if (op->getNumResults() != 0) {
        std::string reason;
        std::optional<SmallVector<IndexRecurrence, 2>> indices = readCarriedIndices(f, reason);
        if (!indices)
          return refuse(reason);
        loop.carried = std::move(*indices);
      }
    } else if (auto w = dyn_cast<scf::WhileOp>(op)) {
      std::string reason;
      std::optional<CountingWhile> counting = readCountingWhile(w, reason);
      if (!counting)
        return refuse(reason);
      loop.counter = counting->counter;
      loop.lower = counting->lower;
      loop.upper = counting->upper;
      loop.body = w.getAfterBody();
      loop.increment = counting->increment;
      loop.carried = std::move(counting->carried);
    } else {
      return refuse(std::string("the nest's loop ") + op->getName().getStringRef().str() +
                    " is none of affine.for, scf.for and scf.while, the loops the record's lowering takes");
    }
    if (!once)
      band.push_back(loop);
    if (band.size() > 3 - nUnit)
      return refuse(nUnit == 0 ? std::string("the nest has more than three loops, and the record's GEMM is a box of "
                                             "three")
                               : "the nest has more than " + std::to_string(3 - nUnit) +
                                     " loops that run more than once, and " + std::to_string(3 - nUnit) +
                                     " of the record's coordinates I, J and K have a level");
    innermostBody = loop.body;
    Operation *inner = nullptr;
    unsigned nested = 0, others = 0;
    for (Operation &child : loop.body->without_terminator()) {
      if (isa<LoopLikeOpInterface>(child)) {
        ++nested;
        inner = &child;
      } else if (!isa<arith::ConstantOp>(child) && !loop.steps(&child)) {
        ++others;
      }
    }
    if (nested == 0)
      break; // the innermost loop: its body is read below
    if (nested > 1 || others != 0)
      return refuse(std::string("the nest is no perfect band: a loop's body holds more than the next loop and "
                                "constants") +
                    (!loop.carried.empty() ? " and the steps of what it carries"
                                            : loop.increment ? " and the step of its counter" : ""));
    op = inner;
  }
  if (batch.size() != batchAt.size())
    return refuse("the record has " + std::to_string(batchAt.size()) + " batch level(s), and the nest " +
                  std::to_string(batch.size()) + " loop(s) where they are");
  if (band.size() != 3 - nUnit)
    return refuse(nUnit == 0 ? "the nest has " + std::to_string(band.size()) +
                                   " loops, and the record's GEMM is a box of three"
                             : "the nest has " + std::to_string(band.size()) + " loop(s) for the GEMM's coordinates, "
                                   "and " + std::to_string(3 - nUnit) +
                                   " of the record's coordinates I, J and K have a level");
  // The band's loops that are loops of the nest; after them, one that is not there for each
  // coordinate without a level: from 0 to 1, with no counter (no index reads a null value).
  const unsigned realLoops = split ? 3 : band.size();
  for (unsigned a = 0; a < 3 && !split; ++a)
    if (unitAxis[a]) {
      BandLoop none;
      none.lower = 0;
      none.upper = 1;
      band.push_back(none);
    }
  SmallVector<Value, 3> counters;
  for (const BandLoop &loop : band)
    counters.push_back(loop.counter);
  // Each carried index as a form of its loop's counter: start + step * (counter - lower). The
  // loop is entered with lower < upper (the record's levels, below), and neither the form's
  // constant nor the value handed on by the last iteration leaves 64 bits, so no value of the
  // recurrence wraps.
  llvm::DenseMap<Value, Form> carriedForms = onceForms;
  for (const auto &entry : minorForms)
    carriedForms[entry.first] = entry.second;
  for (unsigned b = 0; b < batch.size(); ++b)
    carriedForms[batch[b].counter].outer[b] = 1;
  const unsigned nBatch = batch.size();
  for (unsigned p = 0; p < 3; ++p)
    for (const IndexRecurrence &r : band[p].carried) {
      std::optional<int64_t> trips = llvm::checkedSub(band[p].upper, band[p].lower);
      std::optional<int64_t> span = trips ? llvm::checkedMul(r.step, *trips) : std::nullopt;
      std::optional<int64_t> last = span ? llvm::checkedAdd(r.start, *span) : std::nullopt;
      std::optional<int64_t> back = llvm::checkedMul(r.step, band[p].lower);
      std::optional<int64_t> constant = back ? llvm::checkedSub(r.start, *back) : std::nullopt;
      if (!last || !constant)
        return refuse("an index loop " + std::to_string(p) + " of the nest carries overflows 64-bit arithmetic");
      Form form;
      form.coefficient[p] = r.step;
      form.constant = *constant;
      carriedForms[r.inBody] = form;
    }

  // ---------------------------------------------------------------------------------
  // The record's levels, axes and extents are the band's loops.
  // ---------------------------------------------------------------------------------
  const json::Array *levels = fields.array(gemm, "levels", "gemm");
  const json::Object *axes = fields.object(gemm, "axes", "gemm");
  // A pointwise record (exp/k-scatter) has no extents: its family has no I, J and K.
  // A batched record has no extents either: its domain is no box of three levels.
  // Nor has a record with a coordinate that has no level.
  const json::Object *extents = at.pointwise || at.batched || split || at.stepped || at.unitAxes
                                    ? nullptr
                                    : fields.object(gemm, "extents", "gemm");
  if (!levels || !axes || (!extents && !at.pointwise && !at.batched && !split && !at.stepped && !at.unitAxes))
    return refuse("");
  if (!split && levels->size() != realLoops + nBatch)
    return refuse("the record has " + std::to_string(levels->size()) + " levels, and the band " +
                  std::to_string(realLoops) + " loops" +
                  (nBatch ? (leadingBatch == nBatch ? " inside " : " and ") + std::to_string(nBatch) +
                                " batch loop(s)"
                          : ""));
  // The record's level of each loop of the band that is a loop of the nest: its levels that
  // are not of axis P, in their order, as the band's loops are the nest's that are no batch
  // loops, in theirs. With batch levels that are all outermost, level l + nBatch.
  SmallVector<unsigned, 3> bandLevel;
  // Per level of the record: the batch loop it is (first) or the band's loop (second).
  SmallVector<std::pair<int, int>, 5> levelSlot;
  if (!split)
    for (unsigned l = 0; l < levels->size(); ++l) {
      const auto found = llvm::find(batchAt, l);
      if (found != batchAt.end()) {
        levelSlot.push_back({int(found - batchAt.begin()), -1});
      } else {
        levelSlot.push_back({-1, int(bandLevel.size())});
        bandLevel.push_back(l);
      }
    }
  // The record's batch levels are the nest's batch loops: axis P, ascending, with the loop's
  // bounds.
  for (unsigned b = 0; b < nBatch; ++b) {
    const json::Object *level = (*levels)[batchAt[b]].getAsObject();
    std::optional<StringRef> axis = level ? level->getString("axis") : std::nullopt;
    std::optional<bool> descending = level ? level->getBoolean("descending") : std::nullopt;
    std::optional<int64_t> lo = level ? level->getInteger("lower") : std::nullopt;
    std::optional<int64_t> hi = level ? level->getInteger("upper") : std::nullopt;
    const json::Array *list = axes->getArray("P");
    std::optional<int64_t> listed = list && b < list->size() ? (*list)[b].getAsInteger() : std::nullopt;
    // The level's stride is the loop's step, and with a step above 1 the level and the loop
    // take the same values: the same first one and as many.
    const int64_t stride = level ? level->getInteger("stride").value_or(1) : 1;
    const bool sameValues =
        lo && hi && stride == batch[b].step && *lo == batch[b].lower &&
        (stride == 1 ? *hi == batch[b].upper : *hi > *lo && (*hi - *lo + stride - 1) / stride == batch[b].trips());
    if (!axis || *axis != "P" || !descending || *descending || !sameValues || !listed ||
        *listed != (int64_t)batchAt[b])
      return refuse("level " + std::to_string(batchAt[b]) + " of the record is not batch loop " + std::to_string(b) +
                    " of the nest: a batch level is ascending, with its loop's bounds");
  }
  // A level of the record is a loop of the band, or that loop's counter plus a constant: the
  // research may take for a level the subscript every access reads (k + 2, from 2 to 14, of a
  // loop from 0 to 12). Such a level names the same iterations in the same order, each by a
  // number `shift` greater. The shift is the difference of the lower bounds, the extents must
  // be equal, and nothing more is taken on the record's word: the record's closed forms are
  // rewritten to the loop's counter with it and must then be the forms read from the IR.
  std::array<int64_t, 3> lower{}, extent{}; // per axis, of the band's loop
  std::array<int64_t, 3> shift{0, 0, 0};    // per band position: the record's level minus the counter
  std::array<unsigned, 3> levelOf{};        // per axis: the band position
  std::array<bool, 3> seen{false, false, false};
  if (at.pointwise) {
    // exp/k-scatter: a pointwise family's levels are the band's loops, each P; which loop is
    // I, J and K is read off the nest's accesses below.
    for (unsigned l = 0; l < 3; ++l) {
      const json::Object *level = (*levels)[l].getAsObject();
      std::optional<StringRef> axis = level ? level->getString("axis") : std::nullopt;
      std::optional<bool> descending = level ? level->getBoolean("descending") : std::nullopt;
      std::optional<int64_t> lo = level ? level->getInteger("lower") : std::nullopt;
      std::optional<int64_t> hi = level ? level->getInteger("upper") : std::nullopt;
      if (!axis || *axis != "P" || !descending || *descending || !lo || !hi || *lo != band[l].lower ||
          *hi != band[l].upper || *hi <= *lo)
        return refuse("level " + std::to_string(l) + " of the pointwise record is not loop " + std::to_string(l) +
                      " of the nest");
      levelOf[l] = l;
      lower[l] = band[l].lower;
      extent[l] = band[l].upper - band[l].lower;
    }
  } else if (split) {
    // The levels were matched with the nest's loops where the band was read: the band is the
    // three coordinates, in the order I, J, K.
    for (unsigned a = 0; a < 3; ++a) {
      levelOf[a] = a;
      seen[a] = true;
      lower[a] = band[a].lower;
      extent[a] = band[a].upper - band[a].lower;
    }
  } else {
  for (unsigned l = 0; l < realLoops; ++l) {
    const json::Object *level = (*levels)[bandLevel[l]].getAsObject();
    if (!level)
      return refuse("the record is incomplete: a level is no object");
    std::optional<StringRef> axis = fields.string(*level, "axis", "gemm.levels[]");
    std::optional<bool> descending = fields.boolean(*level, "descending", "gemm.levels[]");
    std::optional<int64_t> lo = fields.integer(*level, "lower", "gemm.levels[]");
    std::optional<int64_t> hi = fields.integer(*level, "upper", "gemm.levels[]");
    if (!axis || !descending || !lo || !hi)
      return refuse("");
    unsigned a = 0;
    while (a < 3 && *axis != kAxisName[a])
      ++a;
    std::optional<int64_t> by = llvm::checkedSub(*lo, band[l].lower);
    std::optional<int64_t> end = by ? llvm::checkedAdd(band[l].upper, *by) : std::nullopt;
    // The level's stride is the loop's step. With a step above 1 the level is the loop's
    // counter itself (no constant apart) and takes as many values as the loop runs.
    const int64_t stride = level->getInteger("stride").value_or(1);
    if (stride != band[l].step)
      return refuse("level " + std::to_string(l) + " of the record has the stride " + std::to_string(stride) +
                    ", and loop " + std::to_string(l) + " of the nest steps by " + std::to_string(band[l].step));
    if (stride != 1) {
      if (!by || *by != 0 || *hi <= *lo || (*hi - *lo + stride - 1) / stride != band[l].upper - band[l].lower)
        return refuse("level " + std::to_string(l) + " of the record does not take the values of loop " +
                      std::to_string(l) + " of the nest, which steps by " + std::to_string(stride));
      end = *hi;
    }
    if (a == 3 || seen[a] || *descending || !end || *hi != *end || *hi <= *lo)
      return refuse("level " + std::to_string(l) + " of the record is not loop " + std::to_string(l) +
                    " of the nest: axis, direction or bounds differ");
    if (*by != 0 && at.viewsUnmapped)
      return refuse("level " + std::to_string(l) + " of the record is loop " + std::to_string(l) +
                    " of the nest plus " + std::to_string(*by) +
                    ", and the record has no closed forms to check that against the nest's indices");
    seen[a] = true;
    levelOf[a] = l;
    shift[l] = *by;
    lower[a] = band[l].lower;
    extent[a] = band[l].upper - band[l].lower;
    const json::Array *list = fields.array(*axes, kAxisName[a], "gemm.axes");
    if (!list)
      return refuse("");
    std::optional<int64_t> listed = list->size() == 1 ? (*list)[0].getAsInteger() : std::nullopt;
    if (!listed || *listed != (int64_t)bandLevel[l])
      return refuse(std::string("the record's axis ") + kAxisName[a] + " is not on level " +
                    std::to_string(bandLevel[l]));
  }
  // A coordinate without a level: the loop that is not there, one value.
  for (unsigned a = 0, position = realLoops; a < 3; ++a) {
    if (!unitAxis[a])
      continue;
    if (seen[a])
      return refuse(std::string("the record's axis ") + kAxisName[a] + " has no level, and a level is of it");
    seen[a] = true;
    levelOf[a] = position++;
    lower[a] = 0;
    extent[a] = 1;
  }
  for (unsigned a = 0; a < 3; ++a)
    if (!seen[a])
      return refuse(std::string("the record's axis ") + kAxisName[a] + " is on no loop of the nest");
  if (const json::Array *batchAxis = axes->getArray("P"); batchAxis && !batchAxis->empty() && !at.batched)
    return refuse("the record has a batch axis, which the record's lowering does not map");
  static const char *const extentName[] = {"M", "N", "K"};
  for (unsigned a = 0; a < 3 && !at.batched && !at.stepped && !at.unitAxes; ++a) {
    std::optional<int64_t> e = fields.integer(*extents, extentName[a], "gemm.extents");
    if (!e)
      return refuse("");
    if (*e != extent[a])
      return refuse(std::string("the record's ") + extentName[a] + " is " + std::to_string(*e) + " and the loop of " +
                    kAxisName[a] + " runs " + std::to_string(extent[a]) + " times");
  }
  }

  // ---------------------------------------------------------------------------------
  // The body: one multiply-accumulate, and index arithmetic.
  // ---------------------------------------------------------------------------------
  Block *body = innermostBody;
  SmallVector<Operation *, 3> loads;
  SmallVector<Operation *, 1> stores;
  SmallVector<arith::MulFOp, 1> products;
  SmallVector<arith::AddFOp, 1> sums;
  // Experimental (exp/semgus-indirect-dp): a gather load, dp[...], an integer or index load
  // (memref.load, or affine.load as systolic-cfront writes it) whose value, through at most
  // one index_cast or index_castui, is used only as an index of memref.loads of the body:
  // A[dp[i], k]. It is no access of the update; the formulas match it with the record's
  // gather (below).
  struct GatherValue {
    Operation *load = nullptr;
    Access access;
    bool zeroExtend = false;
  };
  llvm::DenseMap<Value, GatherValue> gatherValues;
  auto onlyIndexOfLoads = [&](Value v) {
    if (v.use_empty())
      return false;
    for (OpOperand &use : v.getUses()) {
      auto user = dyn_cast<memref::LoadOp>(use.getOwner());
      if (!user || user->getBlock() != body || use.getOperandNumber() == 0)
        return false;
    }
    return true;
  };
  // Only a record that gathers lets a load be read so: without one, every nest is read as it
  // was, and a load in an address is refused as before.
  bool recordGathers = false;
  if (const json::Object *views = gemm.getObject("views"))
    for (const char *name : {"A", "B", "C"})
      if (const json::Object *one = views->getObject(name))
        if (const json::Array *dimensions = one->getArray("dimensions"))
          for (const json::Value &dimension : *dimensions)
            if (const json::Object *object = dimension.getAsObject())
              recordGathers = recordGathers || object->getObject("gather");
  for (Operation &op : body->without_terminator()) {
    Operation *load = isa<memref::LoadOp, affine::AffineLoadOp>(op) ? &op : nullptr;
    if (!recordGathers || !load || !load->getResult(0).getType().isSignlessIntOrIndex())
      continue;
    std::optional<Access> tableAccess = accessOf(load);
    if (!tableAccess || tableAccess->operands.empty() ||
        (tableAccess->map && tableAccess->map.getNumResults() != 1))
      continue;
    Value result = load->getResult(0);
    if (onlyIndexOfLoads(result) && result.getType().isIndex()) {
      gatherValues[result] = {load, *tableAccess, false};
      continue;
    }
    if (!result.hasOneUse())
      continue;
    Operation *cast = *result.getUsers().begin();
    if (cast->getBlock() != body || !isa<arith::IndexCastOp, arith::IndexCastUIOp>(cast) ||
        !onlyIndexOfLoads(cast->getResult(0)))
      continue;
    gatherValues[cast->getResult(0)] = {load, *tableAccess, isa<arith::IndexCastUIOp>(cast)};
  }
  llvm::SmallPtrSet<Operation *, 2> gatherLoads;
  SmallVector<Operation *, 2> addressTables; // integer loads of a gathering record's addresses
  for (auto &[value, gather] : gatherValues)
    gatherLoads.insert(gather.load);
  for (Operation &op : body->without_terminator()) {
    if (gatherLoads.contains(&op))
      continue;
    // With a record that gathers, an integer load is a table read for an address (the
    // update's three loads are of f32): C's (exp/general-scatter), checked by the scatter-add.
    if (recordGathers && isa<memref::LoadOp, affine::AffineLoadOp>(op) &&
        op.getResult(0).getType().isSignlessIntOrIndex()) {
      addressTables.push_back(&op);
      continue;
    }
    if (isa<memref::LoadOp, affine::AffineLoadOp>(op))
      loads.push_back(&op);
    else if (isa<memref::StoreOp, affine::AffineStoreOp>(op))
      stores.push_back(&op);
    else if (auto mul = dyn_cast<arith::MulFOp>(op))
      products.push_back(mul);
    else if (auto add = dyn_cast<arith::AddFOp>(op))
      sums.push_back(add);
    else if (isa<arith::CmpIOp>(op) ||
             (isa<arith::SelectOp>(op) && op.getResult(0).getType().isSignlessIntOrIndex()))
      continue; // index arithmetic of an address (exp/general-scatter: C[i > j ? ... : ...])
    else if (!isa<arith::ConstantOp, arith::AddIOp, arith::SubIOp, arith::MulIOp, arith::DivSIOp, arith::DivUIOp,
                   arith::CeilDivSIOp, arith::FloorDivSIOp, arith::RemSIOp, arith::RemUIOp, arith::MinSIOp,
                   arith::MaxSIOp, arith::MinUIOp, arith::MaxUIOp, arith::AndIOp, arith::OrIOp, arith::XOrIOp,
                   arith::ShLIOp, arith::ShRSIOp, arith::ShRUIOp, arith::IndexCastOp, arith::IndexCastUIOp,
                   affine::AffineApplyOp, affine::AffineMinOp, affine::AffineMaxOp>(op))
      return refuse(std::string("the loop body holds ") + op.getName().getStringRef().str() +
                    ", and the record's lowering takes one multiply-accumulate and index arithmetic");
  }
  if (loads.size() != 3 || stores.size() != 1 || products.size() != 1 || sums.size() != 1)
    return refuse("the loop body is not one multiply-accumulate: " + std::to_string(loads.size()) + " loads, " +
                  std::to_string(stores.size()) + " stores, " + std::to_string(products.size()) +
                  " multiplications, " + std::to_string(sums.size()) + " additions");
  std::optional<Access> store = accessOf(stores[0]);
  arith::AddFOp add = sums[0];
  arith::MulFOp mul = products[0];
  Value stored = isa<memref::StoreOp>(stores[0]) ? cast<memref::StoreOp>(stores[0]).getValueToStore()
                                                 : cast<affine::AffineStoreOp>(stores[0]).getValueToStore();
  if (!store || stored != add.getResult())
    return refuse("the store does not write the sum");
  const bool accumulatorFirst = add.getRhs() == mul.getResult();
  if (!accumulatorFirst && add.getLhs() != mul.getResult())
    return refuse("the addition does not add the product");
  Value accumulator = accumulatorFirst ? add.getLhs() : add.getRhs();
  Operation *accumulatorLoad = accumulator.getDefiningOp();
  if (!accumulatorLoad || !llvm::is_contained(loads, accumulatorLoad))
    return refuse("the addition's other operand is no load of the body");
  Operation *factor[2] = {mul.getLhs().getDefiningOp(), mul.getRhs().getDefiningOp()};
  for (Operation *op : factor)
    if (!op || !llvm::is_contained(loads, op) || op == accumulatorLoad)
      return refuse("the product is not of two loads of the body other than the accumulator's");
  if (factor[0] == factor[1])
    return refuse("the product squares one load");
  for (Operation *op : {add.getOperation(), mul.getOperation(), accumulatorLoad, factor[0], factor[1]})
    if (!op->getResult(0).hasOneUse())
      return refuse("a value of the update has another use in the body");
  std::optional<Access> c = accessOf(accumulatorLoad);
  std::optional<Access> f0 = accessOf(factor[0]), f1 = accessOf(factor[1]);
  if (!c || !f0 || !f1)
    return refuse("an access of the update is no load");
  if (c->memref != store->memref)
    return refuse("the accumulator is not read from the memref the sum is stored to");
  Type element = add.getType();
  if (!element.isF32() || mul.getType() != element)
    return refuse("the update is not in f32, the device's binary32");

  // ---------------------------------------------------------------------------------
  // The record's update, flags and accumulator are the nest's.
  // ---------------------------------------------------------------------------------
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
  if (*elementName != nestRecordElementName(element))
    return refuse("the record's element type is " + *elementName + " and the nest's is " +
                  nestRecordElementName(element));
  if (*reduction != "fadd" || *multiply != "fmul" || *sites != 1 || !*sitesAgree)
    return refuse("the record's update is not one site of fadd over fmul");
  if (*first != accumulatorFirst)
    return refuse("the record's addition takes the accumulator on the other side");
  auto namesOf = [](const json::Array &array, std::vector<std::string> &out) {
    for (const json::Value &value : array) {
      std::optional<StringRef> name = value.getAsString();
      if (!name)
        return false;
      out.push_back(name->str());
    }
    return true;
  };
  std::vector<std::string> recordReduction, recordMultiply;
  if (!namesOf(*reductionFlags, recordReduction) || !namesOf(*multiplyFlags, recordMultiply))
    return refuse("the record is incomplete: a flag is no string");
  if (recordReduction != nestRecordFlagNames(add.getFastmath()) ||
      recordMultiply != nestRecordFlagNames(mul.getFastmath()))
    return refuse("the record's flags are not the nest's");
  const bool reassoc = arith::bitEnumContainsAll(add.getFastmath(), arith::FastMathFlags::reassoc);
  const json::Object *reassociation = fields.object(record, "reassociation", "nest");
  if (!reassociation)
    return refuse("");
  std::optional<bool> sourceFlag = reassociation->getBoolean("source_flag_reassoc");
  if (!sourceFlag || *sourceFlag != reassoc)
    return refuse("the record's `reassociation.source_flag_reassoc` is not the nest's flag");

  // ---------------------------------------------------------------------------------
  // The operands: roots of the function, the record's, with static shapes.
  // ---------------------------------------------------------------------------------
  const json::Object *views = fields.object(gemm, "views", "gemm");
  if (!views)
    return refuse("");
  // A, B, C: which factor is A is the record's: A's root.
  std::array<const json::Object *, 3> view{};
  std::array<int64_t, 3> rootNumber{};
  for (unsigned x = 0; x < 3; ++x) {
    view[x] = fields.object(*views, kOperandName[x], "gemm.views");
    const json::Object *root =
        view[x] ? fields.object(*view[x], "root", std::string("gemm.views.") + kOperandName[x]) : nullptr;
    std::optional<int64_t> number =
        root ? fields.integer(*root, "root", std::string("gemm.views.") + kOperandName[x] + ".root") : std::nullopt;
    if (!number)
      return refuse("");
    rootNumber[x] = *number;
  }
  auto rootOf = [&](Value memref) -> int64_t {
    auto found = at.roots->number.find(memref);
    return found == at.roots->number.end() ? -1 : (int64_t)found->second;
  };
  std::array<Access, 3> access; // A, B, C (C: the store; its load is checked against it)
  {
    const int64_t r0 = rootOf(f0->memref), r1 = rootOf(f1->memref), rc = rootOf(store->memref);
    if (r0 < 0 || r1 < 0 || rc < 0)
      return refuse("an operand of the update is no root of the function");
    if (rc != rootNumber[2])
      return refuse("the record's C is root " + std::to_string(rootNumber[2]) + " and the nest stores to root " +
                    std::to_string(rc));
    if (r0 == rootNumber[0] && r1 == rootNumber[1]) {
      access[0] = *f0;
      access[1] = *f1;
    } else if (r1 == rootNumber[0] && r0 == rootNumber[1] && r0 != r1) {
      access[0] = *f1;
      access[1] = *f0;
    } else {
      return refuse("the record's A and B are not the roots the product reads");
    }
    access[2] = *store;
  }
  std::array<MemRefType, 3> type{};
  for (unsigned x = 0; x < 3; ++x) {
    type[x] = dyn_cast<MemRefType>(access[x].memref.getType());
    if (!type[x] || !type[x].hasStaticShape() || !type[x].getLayout().isIdentity() || type[x].getRank() < 1 ||
        type[x].getElementType() != element)
      return refuse(std::string(kOperandName[x]) +
                    " is no memref of static shape and the identity layout over the update's element type");
  }

  // exp/k-scatter: with a pointwise record, I, J and K from the nest: K the one loop A and B
  // both read, I the other loop of A, J the other loop of B.
  if (at.pointwise) {
    Forms forms(counters, carriedForms);
    auto loopsRead = [&](const Access &a, unsigned &mask) -> bool {
      mask = 0;
      SmallVector<std::optional<Form>, 3> f;
      if (a.map) {
        for (AffineExpr expr : a.map.getResults())
          f.push_back(forms.ofExpr(expr, a.map.getNumDims(), a.operands));
      } else {
        for (Value v : a.operands) {
          // exp/gather-kscatter: a gathered index, A[dpA[i]][k], reads its table's index's loops.
          if (auto found = gatherValues.find(v); found != gatherValues.end()) {
            const Access &t = found->second.access;
            f.push_back(t.map ? forms.ofExpr(t.map.getResult(0), t.map.getNumDims(), t.operands)
                              : forms.of(t.operands[0]));
            continue;
          }
          f.push_back(forms.of(v));
        }
      }
      for (const std::optional<Form> &one : f) {
        if (!one)
          return false;
        for (unsigned p = 0; p < 3; ++p)
          if (one->coefficient[p] != 0)
            mask |= 1u << p;
      }
      return true;
    };
    unsigned mA = 0, mB = 0;
    // What the product scatter-add does not read is still one multiply-accumulate per iteration,
    // which the second reading takes (RecordReading::Batches).
    other.wanted = true;
    if (!loopsRead(access[0], mA) || !loopsRead(access[1], mB))
      return refuse("with a pointwise record, A and B must be read at affine forms of the loops");
    const unsigned common = mA & mB, onlyA = mA & ~common, onlyB = mB & ~common;
    if (llvm::popcount(common) != 1 || llvm::popcount(onlyA) != 1 || llvm::popcount(onlyB) != 1)
      return refuse("with a pointwise record, A must read two loops, B two, and one of them both");
    other.wanted = false;
    levelOf = {(unsigned)llvm::countr_zero(onlyA), (unsigned)llvm::countr_zero(onlyB),
               (unsigned)llvm::countr_zero(common)};
    for (unsigned a = 0; a < 3; ++a) {
      lower[a] = band[levelOf[a]].lower;
      extent[a] = band[levelOf[a]].upper - band[levelOf[a]].lower;
    }
  }

  // Experimental: the roots the nest gathers from (dp). Neither A, B nor C.
  llvm::SmallVector<int64_t, 1> gatherRootNumbers;
  SmallVector<Value, 2> tableMemrefs;
  for (auto &[value, gather] : gatherValues)
    tableMemrefs.push_back(gather.access.memref);
  for (Operation *op : addressTables)
    if (std::optional<Access> t = accessOf(op))
      tableMemrefs.push_back(t->memref);
  for (Value tableMemref : tableMemrefs) {
    const int64_t number = rootOf(tableMemref);
    if (number < 0)
      return refuse("the nest gathers from a memref that is no root of the function");
    if (number == rootNumber[0] || number == rootNumber[1] || number == rootNumber[2])
      return refuse("the nest gathers from an operand of the update");
    if (!llvm::is_contained(gatherRootNumbers, number))
      gatherRootNumbers.push_back(number);
  }

  // The separations the record rests on: proofs by an allocation, or (A, C) and (B, C), and,
  // with a gather, (dp, C).
  const json::Array *separations = fields.array(record, "separation", "nest");
  if (!separations)
    return refuse("");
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
    if (!a || !b || *a < 0 || *b < 0 || *a >= (int64_t)at.roots->roots.size() ||
        *b >= (int64_t)at.roots->roots.size())
      return refuse("the record is incomplete: a separation names no two roots of the function");
    if (!*used)
      continue;
    auto is = [&](int64_t x, int64_t y) { return (*a == x && *b == y) || (*a == y && *b == x); };
    if (*kind == "proof") {
      if (at.roots->roots[*a].argument && at.roots->roots[*b].argument)
        return refuse("the record proves two roots apart by an allocation, and both are arguments here");
      continue;
    }
    if (*kind != "assumption")
      return refuse("the record rests on a separation it does not know (" + *kind + ")");
    bool gatherPair = llvm::any_of(gatherRootNumbers, [&](int64_t g) { return is(g, rootNumber[2]); });
    if (!is(rootNumber[0], rootNumber[2]) && !is(rootNumber[1], rootNumber[2]) && !gatherPair)
      return refuse("the record assumes roots " + std::to_string(*a) + " and " + std::to_string(*b) +
                    " apart, and the lowering checks only A and B against C");
  }

  RecordDrivenGemm out;
  out.anchor = anchor;
  out.M = extent[0];
  out.N = extent[1];
  out.K = extent[2];
  out.reassoc = reassoc;
  out.where = at.where;
  for (unsigned x = 0; x < 3; ++x)
    out.operands[x].memref = access[x].memref;
  for (auto &[value, gather] : gatherValues)
    if (!llvm::is_contained(out.gatherTables, gather.access.memref))
      out.gatherTables.push_back(gather.access.memref);

  // The record's affine closed form of dimension d of operand x, over the band's counters
  // (the record's levels are the band's loops, checked above). Failure when the record has
  // none: no such dimension, not affine, a parameter, anything ill-formed. Reads only.
  std::function<LogicalResult(const json::Object *, Form &)> objectForm;
  auto recordForm = [&](unsigned x, unsigned d, Form &form) -> LogicalResult {
    const json::Array *dimensions = view[x]->getArray("dimensions");
    if (!dimensions || d >= dimensions->size())
      return failure();
    return objectForm((*dimensions)[d].getAsObject(), form);
  };
  objectForm = [&](const json::Object *dimension, Form &form) -> LogicalResult {
    if (!dimension)
      return failure();
    std::optional<bool> affine = dimension->getBoolean("affine");
    std::optional<int64_t> constant = dimension->getInteger("constant");
    const json::Array *terms = dimension->getArray("levels");
    const json::Array *parameters = dimension->getArray("parameters");
    if (!affine || !*affine || !constant || !terms || !parameters || !parameters->empty())
      return failure();
    form = Form();
    form.constant = *constant;
    for (const json::Value &value : *terms) {
      const json::Object *term = value.getAsObject();
      std::optional<int64_t> level = term ? term->getInteger("level") : std::nullopt;
      std::optional<int64_t> coefficient = term ? term->getInteger("coefficient") : std::nullopt;
      if (!level || !coefficient || *level < 0 ||
          *level >= (split ? (int64_t)levelParts.size() : (int64_t)levelSlot.size()))
        return failure();
      if (split) {
        // A loop that repeats the GEMM: no form of the record may read it either. Any other
        // level is a digit of a coordinate, or a coordinate over an outer digit and its own.
        if (levelParts[*level].empty() && *coefficient != 0)
          return failure();
        for (const LevelPart &part : levelParts[*level]) {
          int64_t &digit = part.digit == 0 ? form.coefficient[part.axis] : form.minor[part.axis][part.digit - 1];
          std::optional<int64_t> term = llvm::checkedMul(*coefficient, part.times);
          std::optional<int64_t> sum = term ? llvm::checkedAdd(digit, *term) : std::nullopt;
          if (!sum)
            return failure();
          digit = *sum;
        }
        // A digit that counts from its lower bound: the level is lower + step * its ordinal.
        if (levelPlus[*level] != 0) {
          std::optional<int64_t> term = llvm::checkedMul(*coefficient, levelPlus[*level]);
          std::optional<int64_t> sum = term ? llvm::checkedAdd(form.constant, *term) : std::nullopt;
          if (!sum)
            return failure();
          form.constant = *sum;
        }
        continue;
      }
      // A batch level is the counter of its batch loop; the others are the band's.
      const auto [batchLoop, bandLoop] = levelSlot[*level];
      int64_t &into = batchLoop >= 0 ? form.outer[batchLoop] : form.coefficient[bandLoop];
      std::optional<int64_t> sum = llvm::checkedAdd(into, *coefficient);
      if (!sum)
        return failure();
      into = *sum;
    }
    // The record's levels to the band's counters: level = counter + shift.
    for (unsigned l = 0; l < 3; ++l) {
      std::optional<int64_t> term = llvm::checkedMul(form.coefficient[l], shift[l]);
      std::optional<int64_t> sum = term ? llvm::checkedAdd(form.constant, *term) : std::nullopt;
      if (!sum)
        return failure();
      form.constant = *sum;
    }
    if (split && !mergeSplit(form))
      return failure();
    return success();
  };
  auto proved = [&](unsigned x) {
    std::optional<bool> value = view[x]->getBoolean("proved");
    return value && *value;
  };

  // ---------------------------------------------------------------------------------
  // Formulas: the record's closed forms, checked against the nest's index arithmetic.
  // ---------------------------------------------------------------------------------
  if (at.stepped && !gatherValues.empty())
    return refuse("a loop of the nest steps by more than one and an operand is gathered, which the lowering does "
                  "not combine");
  if (split && !gatherValues.empty())
    return refuse("a coordinate of the record has more than one level and an operand is gathered, which the "
                  "lowering does not combine");
  if (at.batched && !gatherValues.empty())
    return refuse("the record's GEMM is batched and an operand is gathered, which the lowering does not combine");
  if (!at.viewsUnmapped) {
    Forms forms(counters, carriedForms);
    auto indexForms = [&](const Access &a, SmallVector<Form, 2> &result) -> bool {
      result.clear();
      if (a.map) {
        for (AffineExpr expr : a.map.getResults()) {
          std::optional<Form> form = forms.ofExpr(expr, a.map.getNumDims(), a.operands);
          if (!form || (split && !mergeSplit(*form)))
            return false;
          result.push_back(*form);
        }
        return true;
      }
      for (Value operand : a.operands) {
        std::optional<Form> form = forms.of(operand);
        if (!form || (split && !mergeSplit(*form)))
          return false;
        result.push_back(*form);
      }
      return true;
    };
    SmallVector<Form, 2> cLoad;
    if (!indexForms(*c, cLoad))
      return refuse("the nest reads C at an index the lowering cannot read as an affine form of its loops");
    // A coordinate may be counted the other way: y' = extent - 1 - y names the same rows (or
    // columns, or terms of the sum) in the other order, in every operand that has the
    // coordinate. For I and J that only renames cells; for K it is another order of the sum,
    // which the tiles change anyway and the floating-point policy permits or refuses as a
    // whole. An explicit view takes positive element strides, so a coordinate along which
    // one has a negative stride is counted the other way, once, and the operands are read
    // again; a stride that is then still not positive is refused as before. Not with a
    // gathered operand, whose packing reads the coordinates as they are.
    std::array<bool, 3> reversed{false, false, false};
    // The batch loops among the band's loops whose counter C reads in no dimension of its own,
    // and C's indices as the nest computes them, for the order of the cells' contributions.
    SmallVector<unsigned, kMaxBatchLoops> sharingBatch;
    SmallVector<Form, 3> cellIndex;
    for (unsigned x = 0; x < 3; ++x) {
      const char *name = kOperandName[x];
      if (!proved(x))
        return refuse(std::string("the record does not prove the view of ") + name);
      // Experimental: an operand read at a gathered index, A[dp[i], k]: each dimension is the
      // record's affine form or the record's gather, the nest's own; the operand is then
      // packed, matrix[r][c] = A[...], and the tiles read the matrix.
      if (x != 2 && !access[x].map &&
          llvm::any_of(access[x].operands, [&](Value v) { return gatherValues.count(v); })) {
        const int64_t rank = type[x].getRank();
        const json::Array *dimensions = view[x]->getArray("dimensions");
        if (!dimensions || (int64_t)dimensions->size() != rank)
          return refuse(std::string("the record's view of ") + name + " does not have the rank of " + name);
        // A form over the band's counters as (base, coefficient over the operand's roles).
        auto overRoles = [&](const Form &f, std::array<int64_t, 2> &coefficient, int64_t &base,
                             std::string &problem) -> bool {
          coefficient = {0, 0};
          std::optional<int64_t> b = f.constant;
          for (unsigned p = 0; p < 3; ++p) {
            if (f.coefficient[p] == 0)
              continue;
            int role = -1;
            for (int r = 0; r < 2; ++r)
              if (levelOf[kRolesOf[x][r]] == p)
                role = r;
            if (role < 0) {
              problem = "reads the loop of a coordinate that is none of its roles";
              return false;
            }
            coefficient[role] = f.coefficient[p];
            std::optional<int64_t> term = llvm::checkedMul(f.coefficient[p], lower[kRolesOf[x][role]]);
            b = b && term ? llvm::checkedAdd(*b, *term) : std::nullopt;
          }
          if (!b) {
            problem = "overflows 64-bit arithmetic";
            return false;
          }
          base = *b;
          return true;
        };
        // The index's range over the box, inside [0, size).
        auto inside = [&](const std::array<int64_t, 2> &coefficient, int64_t base, int64_t size) {
          std::optional<int64_t> lo = base, hi = base;
          for (int r = 0; r < 2; ++r) {
            std::optional<int64_t> span = llvm::checkedMul(coefficient[r], extent[kRolesOf[x][r]] - 1);
            if (!span || !lo || !hi)
              return false;
            lo = llvm::checkedAdd(*lo, std::min<int64_t>(*span, 0));
            hi = llvm::checkedAdd(*hi, std::max<int64_t>(*span, 0));
          }
          return lo && hi && *lo >= 0 && *hi < size;
        };
        SmallVector<DrivenOperand::DrivenGather, 2> pack;
        for (int64_t d = 0; d < rank; ++d) {
          const std::string where = "dimension " + std::to_string(d) + " of " + name;
          const json::Object *dimension = (*dimensions)[d].getAsObject();
          const json::Object *gather = dimension ? dimension->getObject("gather") : nullptr;
          Value index = access[x].operands[d];
          DrivenOperand::DrivenGather one;
          std::string problem;
          auto found = gatherValues.find(index);
          if (found == gatherValues.end()) {
            if (gather)
              return refuse("the record gathers " + where + ", and the nest does not");
            Form mine;
            std::optional<Form> theirs = forms.of(index);
            if (failed(recordForm(x, d, mine)) || !theirs || !(mine == *theirs))
              return refuse("the record's form of " + where + " is not the nest's index");
            if (!overRoles(*theirs, one.coefficient, one.base, problem))
              return refuse(where + " " + problem);
            if (!inside(one.coefficient, one.base, type[x].getDimSize(d)))
              return refuse(std::string(name) + " is read out of bounds along dimension " + std::to_string(d));
            pack.push_back(one);
            continue;
          }
          // The gather: the record's root, extension, element and index are the nest's.
          if (!gather)
            return refuse("the nest gathers " + where + ", and the record does not");
          const Access &tableAccess = found->second.access;
          const Type loadedType = found->second.load->getResult(0).getType();
          auto tableType = dyn_cast<MemRefType>(tableAccess.memref.getType());
          const json::Object *gatherRoot = gather->getObject("root");
          std::optional<int64_t> gatherRootNumber = gatherRoot ? gatherRoot->getInteger("root") : std::nullopt;
          std::optional<StringRef> extend = gather->getString("extend");
          std::optional<StringRef> elementText = gather->getString("element");
          const json::Array *gatherIndex = gather->getArray("index");
          if (!gatherRootNumber || !extend || !elementText || !gatherIndex)
            return refuse("the record is incomplete: the gather of " + where);
          if (*gatherRootNumber != rootOf(tableAccess.memref))
            return refuse("the record gathers " + where + " from root " + std::to_string(*gatherRootNumber) +
                          ", and the nest from root " + std::to_string(rootOf(tableAccess.memref)));
          if (!tableType || !tableType.hasStaticShape() || !tableType.getLayout().isIdentity() ||
              tableType.getRank() != 1 || gatherIndex->size() != 1)
            return refuse("the nest gathers " + where + " from no one-dimensional memref of static shape");
          const bool isIndex = loadedType.isIndex();
          const unsigned width = isIndex ? indexWidth : loadedType.getIntOrFloatBitWidth();
          const char *nestExtend = isIndex ? "none" : found->second.zeroExtend ? "zext" : "sext";
          if (*elementText != "bv" + std::to_string(width) || *extend != nestExtend)
            return refuse("the record's gather of " + where + " is " + *extend + " of " + *elementText +
                          ", and the nest's is " + nestExtend + " of bv" + std::to_string(width));
          Form mine;
          std::optional<Form> theirs =
              tableAccess.map ? forms.ofExpr(tableAccess.map.getResult(0), tableAccess.map.getNumDims(),
                                             tableAccess.operands)
                              : forms.of(tableAccess.operands[0]);
          if (failed(objectForm((*gatherIndex)[0].getAsObject(), mine)) || !theirs || !(mine == *theirs))
            return refuse("the record's index of the gather of " + where + " is not the nest's");
          if (!overRoles(*theirs, one.coefficient, one.base, problem))
            return refuse("the gather of " + where + " " + problem);
          if (!inside(one.coefficient, one.base, tableType.getDimSize(0)))
            return refuse("the gather of " + where + " reads its table out of bounds");
          one.gathered = true;
          one.table = tableAccess.memref;
          one.zeroExtend = found->second.zeroExtend;
          pack.push_back(one);
        }
        out.operands[x].pack = std::move(pack);
        // The tiles read the packed rows x columns matrix as it is.
        out.operands[x].dimensions.push_back({0, 1, 0});
        out.operands[x].dimensions.push_back({1, 1, 0});
        continue;
      }
      SmallVector<Form, 2> nest;
      if (!indexForms(access[x], nest))
        return refuse(std::string("the nest reads ") + name +
                      " at an index the lowering cannot read as an affine form of its loops");
      if (x == 2 && nest != cLoad)
        return refuse("the update does not read the cell of C it writes");
      const int64_t rank = type[x].getRank();
      const json::Array *dimensions = view[x]->getArray("dimensions");
      if (!dimensions || (int64_t)dimensions->size() != rank)
        return refuse(std::string("the record's view of ") + name + " has " +
                      std::to_string(dimensions ? dimensions->size() : 0) + " dimensions, and " + name +
                      " has rank " + std::to_string(rank));
      // Per dimension: the record's form, which must be the nest's; then its index as the
      // operand's two coordinates y (each its counter from its lower bound) would give it:
      // base + coefficient[0] * y_row + coefficient[1] * y_column. A coordinate that is none of
      // the operand's roles is no part of its index.
      SmallVector<std::array<int64_t, 2>, 2> coefficient(rank, {0, 0});
      SmallVector<int64_t, 2> base(rank, 0);
      for (int64_t d = 0; d < rank; ++d) {
        Form mine;
        if (failed(recordForm(x, d, mine)))
          return refuse(std::string("the record has no affine closed form for dimension ") + std::to_string(d) +
                        " of the view of " + name);
        if (!(mine == nest[d]))
          return refuse(std::string("dimension ") + std::to_string(d) + " of the record's view of " + name +
                        " is not the nest's index: " + formText(nest[d]));
        std::optional<int64_t> b = nest[d].constant;
        for (unsigned p = 0; p < 3; ++p) {
          if (nest[d].coefficient[p] == 0)
            continue;
          int role = -1;
          for (int r = 0; r < 2; ++r)
            if (levelOf[kRolesOf[x][r]] == p)
              role = r;
          if (role < 0)
            return refuse(std::string("dimension ") + std::to_string(d) + " of " + name +
                          " reads the loop of a coordinate that is none of its roles");
          // Over the coordinate's ordinal y: the counter is lower + step * y.
          std::optional<int64_t> perOrdinal = llvm::checkedMul(nest[d].coefficient[p], band[p].step);
          if (!perOrdinal)
            return refuse(std::string("the indices of ") + name + " overflow 64-bit arithmetic");
          coefficient[d][role] = *perOrdinal;
          std::optional<int64_t> term = llvm::checkedMul(nest[d].coefficient[p], lower[kRolesOf[x][role]]);
          b = b && term ? llvm::checkedAdd(*b, *term) : std::nullopt;
        }
        if (!b)
          return refuse(std::string("the indices of ") + name + " overflow 64-bit arithmetic");
        base[d] = *b;
        // A coordinate counted the other way: the index at y' = 0 is the one at y = extent - 1.
        for (int r = 0; r < 2; ++r) {
          if (!reversed[kRolesOf[x][r]] || coefficient[d][r] == 0)
            continue;
          std::optional<int64_t> span = llvm::checkedMul(coefficient[d][r], extent[kRolesOf[x][r]] - 1);
          std::optional<int64_t> moved = span ? llvm::checkedAdd(base[d], *span) : std::nullopt;
          if (!moved || coefficient[d][r] == std::numeric_limits<int64_t>::min())
            return refuse(std::string("the indices of ") + name + " overflow 64-bit arithmetic");
          base[d] = *moved;
          coefficient[d][r] = -coefficient[d][r];
        }
        // The dimension's indices over the box, which must lie inside it.
        std::optional<int64_t> lo = base[d], hi = base[d];
        for (int r = 0; r < 2; ++r) {
          std::optional<int64_t> span = llvm::checkedMul(coefficient[d][r], extent[kRolesOf[x][r]] - 1);
          if (!span || !lo || !hi)
            return refuse(std::string("the indices of ") + name + " overflow 64-bit arithmetic");
          lo = llvm::checkedAdd(*lo, std::min<int64_t>(*span, 0));
          hi = llvm::checkedAdd(*hi, std::max<int64_t>(*span, 0));
        }
        // And over the batch loops' counters, which the dimension may read.
        for (unsigned q = 0; q < nBatch && lo && hi; ++q) {
          std::optional<int64_t> first = llvm::checkedMul(nest[d].outer[q], batch[q].lower);
          std::optional<int64_t> last = llvm::checkedMul(nest[d].outer[q], batch[q].last());
          lo = first && last ? llvm::checkedAdd(*lo, std::min(*first, *last)) : std::nullopt;
          hi = first && last ? llvm::checkedAdd(*hi, std::max(*first, *last)) : std::nullopt;
        }
        if (!lo || !hi)
          return refuse(std::string("the indices of ") + name + " overflow 64-bit arithmetic");
        if (*lo < 0 || *hi >= type[x].getDimSize(d))
          return refuse(std::string(name) + " is read out of bounds along dimension " + std::to_string(d));
      }
      // A batch loop among the band's loops is emitted outermost, out of the loops that were
      // around it. Where C reads its counter in a dimension of its own, one that reads neither a
      // coordinate nor another batch loop, two iterations of the loop write different cells: the
      // contributions of a cell are all of one iteration, and the order they come in among
      // themselves is the order of the other loops, which stays. Where it does not, a cell may
      // be written at two of its iterations, and whether its contributions keep their order is
      // evaluated once the operands are read (below).
      if (x == 2) {
        sharingBatch.clear();
        for (unsigned q = leadingBatch; q < nBatch; ++q) {
          bool own = false;
          for (int64_t d = 0; d < rank && !own; ++d) {
            own = nest[d].outer[q] != 0;
            for (unsigned p = 0; p < 3; ++p)
              own = own && nest[d].coefficient[p] == 0;
            for (unsigned o = 0; o < nBatch; ++o)
              own = own && (o == q || nest[d].outer[o] == 0);
          }
          if (!own)
            sharingBatch.push_back(q);
        }
        cellIndex.assign(nest.begin(), nest.end());
      }
      // One role per dimension of a rank-2 memref, each with a nonzero scale: a subview.
      bool rolePure = rank == 2;
      for (int64_t d = 0; d < rank && rolePure; ++d)
        rolePure = (coefficient[d][0] != 0) != (coefficient[d][1] != 0) &&
                   nest[d].outer == std::array<int64_t, kMaxBatchLoops>{};
      if (rolePure && (coefficient[0][0] != 0) == (coefficient[1][0] != 0))
        rolePure = false; // both dimensions read one role
      // A batched GEMM: an operand of any rank whose two roles are each read alone in one
      // dimension, the others holding no role (a batch dimension, a fixed index). A subview
      // too, taken at the batch loops' counters, and of either direction along a role.
      if (!rolePure && nBatch) {
        int rows = 0, columns = 0, mixed = 0;
        for (int64_t d = 0; d < rank; ++d) {
          rows += coefficient[d][0] != 0 && coefficient[d][1] == 0;
          columns += coefficient[d][1] != 0 && coefficient[d][0] == 0;
          mixed += coefficient[d][0] != 0 && coefficient[d][1] != 0;
        }
        if (rows == 1 && columns == 1 && mixed == 0) {
          for (int64_t d = 0; d < rank; ++d) {
            const int role = coefficient[d][0] != 0 ? 0 : coefficient[d][1] != 0 ? 1 : -1;
            out.operands[x].dimensions.push_back({role, role < 0 ? 0 : coefficient[d][role], base[d]});
            out.operands[x].batchCoefficients.push_back(
                SmallVector<int64_t, 2>(nest[d].outer.begin(), nest[d].outer.begin() + nBatch));
          }
          continue;
        }
      }
      if (rolePure) {
        for (int64_t d = 0; d < 2; ++d) {
          const int role = coefficient[d][0] != 0 ? 0 : 1;
          out.operands[x].dimensions.push_back({role, coefficient[d][role], base[d]});
        }
        continue;
      }
      // Otherwise an explicit view: the element address is affine in (y_row, y_column),
      // elementOffset + elementStride[0] * y_row + elementStride[1] * y_column, over the
      // memref's row-major strides.
      SmallVector<int64_t, 4> rowMajor(rank, 1);
      for (int64_t d = rank - 2; d >= 0; --d) {
        std::optional<int64_t> s = llvm::checkedMul(rowMajor[d + 1], type[x].getDimSize(d + 1));
        if (!s)
          return refuse(std::string("the strides of ") + name + " overflow 64-bit arithmetic");
        rowMajor[d] = *s;
      }
      std::optional<int64_t> offset = int64_t(0);
      std::array<std::optional<int64_t>, 2> stride{int64_t(0), int64_t(0)};
      for (int64_t d = 0; d < rank; ++d) {
        std::optional<int64_t> t = llvm::checkedMul(rowMajor[d], base[d]);
        offset = offset && t ? llvm::checkedAdd(*offset, *t) : std::nullopt;
        for (int r = 0; r < 2; ++r) {
          std::optional<int64_t> u = llvm::checkedMul(rowMajor[d], coefficient[d][r]);
          stride[r] = stride[r] && u ? llvm::checkedAdd(*stride[r], *u) : std::nullopt;
        }
      }
      // A batched GEMM: what one step of each batch loop's counter adds to the element offset.
      SmallVector<int64_t, 2> batchStride(nBatch, 0);
      for (int64_t d = 0; d < rank && offset; ++d)
        for (unsigned q = 0; q < nBatch; ++q) {
          std::optional<int64_t> u = llvm::checkedMul(rowMajor[d], nest[d].outer[q]);
          std::optional<int64_t> sum = u ? llvm::checkedAdd(batchStride[q], *u) : std::nullopt;
          if (!sum) {
            offset = std::nullopt;
            break;
          }
          batchStride[q] = *sum;
        }
      if (!offset || !stride[0] || !stride[1])
        return refuse(std::string("the element addresses of ") + name + " overflow 64-bit arithmetic");
      std::array<int64_t, 2> roleExtent{extent[kRolesOf[x][0]], extent[kRolesOf[x][1]]};
      bool restart = false;
      for (int r = 0; r < 2; ++r) {
        if (roleExtent[r] == 1) {
          stride[r] = 1; // a unit dimension: no stride
          continue;
        }
        if (*stride[r] <= 0) {
          const unsigned axis = kRolesOf[x][r];
          const bool gathers =
              llvm::any_of(out.operands, [](const DrivenOperand &o) { return !o.pack.empty(); }) ||
              !gatherValues.empty();
          if (*stride[r] < 0 && !reversed[axis] && !gathers) {
            reversed[axis] = true;
            restart = true;
            break;
          }
          return refuse(std::string("the view of ") + name + " has the element stride " +
                        std::to_string(*stride[r]) + " along " + kAxisName[kRolesOf[x][r]] +
                        ", and an explicit view takes positive strides");
        }
      }
      if (restart) {
        // Every operand again, with the coordinate counted the other way.
        for (DrivenOperand &operand : out.operands) {
          operand.dimensions.clear();
          operand.explicitView = false;
          operand.elementBatchCoefficients.clear();
          operand.batchCoefficients.clear();
        }
        x = unsigned(-1);
        continue;
      }
      // C's view must be one to one: no (d_row, d_column) other than (0, 0) inside the box
      // with stride[0] * d_row + stride[1] * d_column = 0.
      if (x == 2) {
        for (int64_t dr = -(roleExtent[0] - 1); dr <= roleExtent[0] - 1; ++dr) {
          std::optional<int64_t> lhs = llvm::checkedMul(*stride[0], dr);
          if (!lhs)
            return refuse("the element addresses of C overflow 64-bit arithmetic");
          if (*lhs % *stride[1] != 0)
            continue;
          const int64_t dc = -*lhs / *stride[1];
          if ((dr != 0 || dc != 0) && dc > -roleExtent[1] && dc < roleExtent[1])
            return refuse("two cells of C share an address: the view of C is not one to one");
        }
      }
      out.operands[x].explicitView = true;
      out.operands[x].elementOffset = *offset;
      out.operands[x].elementStrides = {*stride[0], *stride[1]};
      out.operands[x].elementBatchCoefficients.assign(batchStride.begin(), batchStride.end());
    }
    // A batch loop from among the band's loops two of whose iterations may write one cell. With
    // the batch loops around the GEMM, a cell gets its contributions batch iteration by batch
    // iteration; in the nest it got them in the nest's order. They are the same order exactly
    // when, along the contributions of each cell in the nest's order, the place of the batch
    // iteration among the emitted batch loops never goes back (within one batch iteration a
    // cell is one (I, J), C's view being one to one there, and its contributions are those of
    // K, in the order of K's loop as in any GEMM). Evaluated at every iteration of the nest,
    // with each such loop run upward, and where that fails downward.
    std::array<bool, kMaxBatchLoops> batchDown{};
    if (!sharingBatch.empty()) {
      const std::string which = "batch loop " + std::to_string(sharingBatch.front()) + " of the nest";
      // The nest's loops that the record has a level for, in the nest's order.
      struct NestLoop {
        bool isBatch;
        unsigned index;
        int64_t lower, step, trips;
      };
      SmallVector<NestLoop, 5> order;
      for (const auto &[batchLoop, bandLoop] : levelSlot) {
        if (batchLoop >= 0)
          order.push_back({true, unsigned(batchLoop), batch[batchLoop].lower, batch[batchLoop].step,
                           batch[batchLoop].trips()});
        else
          order.push_back({false, unsigned(bandLoop), band[bandLoop].lower, band[bandLoop].step,
                           band[bandLoop].upper - band[bandLoop].lower});
      }
      std::optional<int64_t> points = int64_t(1);
      for (const NestLoop &loop : order)
        points = points && *points <= kOncePoints ? llvm::checkedMul(*points, loop.trips) : std::nullopt;
      if (!points || *points > kOncePoints)
        return refuse(which + " is inside a loop of the GEMM, C reads its counter in no dimension of its own, and "
                      "the nest runs more iterations than the order of its cells' sums is checked at");
      // A cell of C: its element offset, row-major over the memref's shape (every index is
      // inside its dimension, checked above).
      const int64_t cRank = type[2].getRank();
      SmallVector<int64_t, 4> rowMajor(cRank, 1);
      for (int64_t d = cRank - 2; d >= 0; --d) {
        std::optional<int64_t> stride = llvm::checkedMul(rowMajor[d + 1], type[2].getDimSize(d + 1));
        if (!stride)
          return refuse("the strides of C overflow 64-bit arithmetic");
        rowMajor[d] = *stride;
      }
      // Whether every cell's contributions keep their order with these directions; false too
      // when an address overflows.
      using Place = std::array<int64_t, kMaxBatchLoops>;
      auto keepsOrder = [&](const std::array<bool, kMaxBatchLoops> &down) {
        llvm::DenseMap<int64_t, Place> latest; // per cell: its latest batch iteration's place
        SmallVector<int64_t, 5> ordinal(order.size(), 0);
        while (true) {
          std::array<int64_t, 3> counter{0, 0, 0};
          std::array<int64_t, kMaxBatchLoops> batchCounter{};
          Place place{};
          for (unsigned n = 0; n < order.size(); ++n) {
            const NestLoop &loop = order[n];
            const int64_t value = loop.lower + loop.step * ordinal[n];
            if (!loop.isBatch) {
              counter[loop.index] = value;
              continue;
            }
            batchCounter[loop.index] = value;
            place[loop.index] = down[loop.index] ? loop.trips - 1 - ordinal[n] : ordinal[n];
          }
          std::optional<int64_t> cell = int64_t(0);
          for (int64_t d = 0; d < cRank && cell; ++d) {
            std::optional<int64_t> index = cellIndex[d].constant;
            for (unsigned p = 0; p < 3 && index; ++p) {
              std::optional<int64_t> term = llvm::checkedMul(cellIndex[d].coefficient[p], counter[p]);
              index = term ? llvm::checkedAdd(*index, *term) : std::nullopt;
            }
            for (unsigned q = 0; q < kMaxBatchLoops && index; ++q) {
              std::optional<int64_t> term = llvm::checkedMul(cellIndex[d].outer[q], batchCounter[q]);
              index = term ? llvm::checkedAdd(*index, *term) : std::nullopt;
            }
            std::optional<int64_t> scaled = index ? llvm::checkedMul(rowMajor[d], *index) : std::nullopt;
            cell = scaled ? llvm::checkedAdd(*cell, *scaled) : std::nullopt;
          }
          if (!cell)
            return false;
          auto [slot, first] = latest.try_emplace(*cell, place);
          if (!first) {
            if (place < slot->second)
              return false;
            slot->second = place;
          }
          int n = int(order.size()) - 1;
          for (; n >= 0; --n) {
            if (++ordinal[n] < order[n].trips)
              break;
            ordinal[n] = 0;
          }
          if (n < 0)
            return true;
        }
      };
      bool kept = false;
      for (unsigned mask = 0; mask < (1u << sharingBatch.size()) && !kept; ++mask) {
        std::array<bool, kMaxBatchLoops> down{};
        for (unsigned n = 0; n < sharingBatch.size(); ++n)
          down[sharingBatch[n]] = (mask >> n) & 1;
        if (keepsOrder(down)) {
          batchDown = down;
          kept = true;
        }
      }
      if (!kept)
        return refuse(which + " is inside a loop of the GEMM, and two of its iterations write one cell of C: with "
                      "the loop around the GEMM, upward or downward, that cell's contributions would come in "
                      "another order than the nest's");
      // A loop run downward: the emitted loop's counter b' stands for lower + last - b', so each
      // operand reads base + c * (lower + last) - c * b' where it read base + c * b.
      for (unsigned q = 0; q < nBatch; ++q) {
        if (!batchDown[q])
          continue;
        const int64_t turn = batch[q].lower + batch[q].last();
        for (DrivenOperand &operand : out.operands) {
          if (operand.explicitView) {
            if (q >= operand.elementBatchCoefficients.size())
              continue;
            std::optional<int64_t> moved = llvm::checkedMul(operand.elementBatchCoefficients[q], turn);
            std::optional<int64_t> offset = moved ? llvm::checkedAdd(operand.elementOffset, *moved) : std::nullopt;
            if (!offset || operand.elementBatchCoefficients[q] == std::numeric_limits<int64_t>::min())
              return refuse("the element addresses of an operand overflow 64-bit arithmetic");
            operand.elementOffset = *offset;
            operand.elementBatchCoefficients[q] = -operand.elementBatchCoefficients[q];
            continue;
          }
          for (unsigned d = 0; d < operand.batchCoefficients.size() && d < operand.dimensions.size(); ++d) {
            int64_t &coefficient = operand.batchCoefficients[d][q];
            std::optional<int64_t> moved = llvm::checkedMul(coefficient, turn);
            std::optional<int64_t> offset = moved ? llvm::checkedAdd(operand.dimensions[d].offset, *moved) : std::nullopt;
            if (!offset || coefficient == std::numeric_limits<int64_t>::min())
              return refuse("the indices of an operand overflow 64-bit arithmetic");
            operand.dimensions[d].offset = *offset;
            coefficient = -coefficient;
          }
        }
      }
    }
    for (const BatchLoop &loop : batch)
      out.batchLoops.push_back({loop.lower, loop.upper, loop.step});
    // The loops that repeat the GEMM are emitted like batch loops that no operand reads.
    for (const auto &[low, high] : repeats) {
      out.batchLoops.push_back({low, high, 1});
      out.batchTrips *= high - low;
      out.repeated = true;
    }
    if (nBatch) {
      int64_t trips = 1;
      for (const BatchLoop &loop : batch)
        trips *= loop.trips();
      out.batchTrips = trips;
    }
    out.summary = "formulas: the record's views of A, B and C are the nest's own index arithmetic";
    for (unsigned a = 0; a < 3; ++a)
      if (reversed[a])
        out.summary += std::string("; ") + kAxisName[a] + " counted downward";
    for (unsigned a = 0; a < 3; ++a)
      if (band[levelOf[a]].step != 1)
        out.summary += std::string("; the loop of ") + kAxisName[a] + " steps by " +
                       std::to_string(band[levelOf[a]].step);
    for (unsigned a = 0; a < 3; ++a)
      if (unitAxis[a] && !(at.demoted && int(a) == at.demotedAxis))
        out.summary += std::string("; ") + kAxisName[a] + " has one value and no loop";
    if (nUnit == 3)
      out.summary += "; every loop of the nest a batch loop, one multiply-accumulate per iteration in the nest's "
                     "order";
    if (at.demoted)
      out.summary += std::string("; ordered output batches: two outputs of the record may share a cell of C, so the "
                                 "loop of ") +
                     kAxisName[at.demotedAxis] +
                     ", the nest's outermost, is kept as a batch loop, one GEMM per iteration in the nest's order, "
                     "C's view one to one within each";
    for (const Untiled &one : untiled)
      out.summary += "; " + one.what + " is a tiling, " + std::to_string(one.tiling.tiles) + " tile(s) by " +
                     std::to_string(one.tiling.step) + " whose windows cover " + std::to_string(one.tiling.start) +
                     " to " + std::to_string(one.tiling.end) + " once";
    if (leadingBatch < nBatch) {
      out.summary += "; " + std::to_string(nBatch - leadingBatch) +
                     " batch loop(s) from among the GEMM's loops now around it, " +
                     (sharingBatch.empty() ? "each read by C in a dimension of its own"
                                           : "every cell's contributions in the nest's order at each of the nest's "
                                             "iterations");
      for (unsigned q = 0; q < nBatch; ++q)
        if (batchDown[q])
          out.summary += ", batch loop " + std::to_string(q) + " run downward for that";
    }
    for (unsigned a = 0; a < 3; ++a)
      if (tiling[a].tile >= 0)
        out.summary += std::string("; ") + kAxisName[a] + " tiled: " + std::to_string(tiling[a].tiles) +
                       " tile(s) of loop " + std::to_string(tiling[a].tile) + " by " + std::to_string(tiling[a].step) +
                       ", whose windows cover " + std::to_string(tiling[a].start) + " to " +
                       std::to_string(tiling[a].end) + " once";
    for (unsigned a = 0; a < 3; ++a)
      if (!digitExtent[a].empty())
        out.summary += std::string("; ") + kAxisName[a] + " counted over " +
                       (digitExtent[a].size() == 1 ? std::string("two")
                                                   : std::to_string(digitExtent[a].size() + 1)) +
                       " loops";
    if (!repeats.empty())
      out.summary += "; " + std::to_string(repeats.size()) + " loop(s) that repeat the GEMM kept around the tiles";
    if (!out.gatherTables.empty())
      out.summary += "; A or B packed by the record's gather before the tiles";
    return out;
  }

  // ---------------------------------------------------------------------------------
  // exp/general-scatter: a C that is no view of its memref. Track A, C's row a bijection
  // (a i + b) mod M inverted in closed form; Track B, any address of (i, j) the nest
  // computes, through read-only tables, with collisions, by a scatter-add through a
  // run-time inverse map. Both read A and B by their affine forms, packed. Otherwise the
  // tables below.
  // ---------------------------------------------------------------------------------
  {
    Forms forms(counters, carriedForms);
    auto formsOf = [&](const Access &a, SmallVector<std::optional<Form>, 3> &result) {
      result.clear();
      if (a.map) {
        for (AffineExpr expr : a.map.getResults())
          result.push_back(forms.ofExpr(expr, a.map.getNumDims(), a.operands));
      } else {
        for (Value v : a.operands)
          result.push_back(forms.of(v));
      }
    };
    // A form over the band's counters as base + coefficient . (y_role0, y_role1) of operand x.
    auto overRoles = [&](unsigned x, const Form &f, std::array<int64_t, 2> &coefficient,
                         int64_t &base) -> bool {
      coefficient = {0, 0};
      std::optional<int64_t> b = f.constant;
      for (unsigned p = 0; p < 3; ++p) {
        if (f.coefficient[p] == 0)
          continue;
        int role = -1;
        for (int r = 0; r < 2; ++r)
          if (levelOf[kRolesOf[x][r]] == p)
            role = r;
        if (role < 0)
          return false;
        coefficient[role] = f.coefficient[p];
        std::optional<int64_t> term = llvm::checkedMul(f.coefficient[p], lower[kRolesOf[x][role]]);
        b = b && term ? llvm::checkedAdd(*b, *term) : std::nullopt;
      }
      if (!b)
        return false;
      base = *b;
      return true;
    };
    auto inside = [&](unsigned x, const std::array<int64_t, 2> &coefficient, int64_t base, int64_t size) {
      std::optional<int64_t> lo = base, hi = base;
      for (int r = 0; r < 2; ++r) {
        std::optional<int64_t> span = llvm::checkedMul(coefficient[r], extent[kRolesOf[x][r]] - 1);
        if (!span || !lo || !hi)
          return false;
        lo = llvm::checkedAdd(*lo, std::min<int64_t>(*span, 0));
        hi = llvm::checkedAdd(*hi, std::max<int64_t>(*span, 0));
      }
      return lo && hi && *lo >= 0 && *hi < size;
    };
    // A or B packed by its affine forms: matrix (row, column) = (role 0, role 1).
    auto packOf = [&](unsigned x, SmallVector<DrivenOperand::DrivenGather, 2> &pack,
                      std::string &problem) -> bool {
      SmallVector<std::optional<Form>, 3> f;
      formsOf(access[x], f);
      pack.clear();
      for (unsigned d = 0; d < f.size(); ++d) {
        DrivenOperand::DrivenGather one;
        // exp/gather-kscatter: a gathered index, A[dpA[i]][k] or B[k][dpB[j]], packed as the
        // gather path packs it: the table read at an affine form of the operand's roles, inside
        // the table; the rows it gives are the program's own, checked by the shim.
        auto found = access[x].map ? gatherValues.end() : gatherValues.find(access[x].operands[d]);
        if (found != gatherValues.end()) {
          const Access &t = found->second.access;
          auto tableType = dyn_cast<MemRefType>(t.memref.getType());
          std::optional<Form> index = t.map ? forms.ofExpr(t.map.getResult(0), t.map.getNumDims(), t.operands)
                                            : forms.of(t.operands[0]);
          if (!tableType || !tableType.hasStaticShape() || tableType.getRank() != 1 || !index ||
              !overRoles(x, *index, one.coefficient, one.base) ||
              !inside(x, one.coefficient, one.base, tableType.getDimSize(0))) {
            problem = std::string("dimension ") + std::to_string(d) + " of " + kOperandName[x] +
                      " gathers at no affine form of its roles inside its table";
            return false;
          }
          one.gathered = true;
          one.table = t.memref;
          one.zeroExtend = found->second.zeroExtend;
          pack.push_back(one);
          continue;
        }
        if (!f[d] || !overRoles(x, *f[d], one.coefficient, one.base)) {
          problem = std::string("dimension ") + std::to_string(d) + " of " + kOperandName[x] +
                    " is no affine form of its roles";
          return false;
        }
        if (!inside(x, one.coefficient, one.base, type[x].getDimSize(d))) {
          problem = std::string(kOperandName[x]) + " is read out of bounds along dimension " + std::to_string(d);
          return false;
        }
        pack.push_back(one);
      }
      return true;
    };
    auto sameIndex = [](const Access &a, const Access &b) { return a.map == b.map && a.operands == b.operands; };
    const Access &st = access[2];

    // Track A.
    std::string whyA;
    auto trackA = [&]() -> bool {
      if (type[2].getRank() != 2) {
        whyA = "C is not of rank 2";
        return false;
      }
      if (!sameIndex(*c, st)) {
        whyA = "the update reads C at other index values than it writes";
        return false;
      }
      std::optional<Form> inner;
      int64_t modulus = 0;
      int modDim = -1;
      std::array<std::optional<Form>, 2> plain;
      for (unsigned d = 0; d < 2; ++d) {
        std::optional<Form> in;
        int64_t m = 0;
        if (st.map) {
          AffineExpr e = st.map.getResult(d);
          if (e.getKind() == AffineExprKind::Mod)
            if (auto k = dyn_cast<AffineConstantExpr>(cast<AffineBinaryOpExpr>(e).getRHS())) {
              m = k.getValue();
              in = forms.ofExpr(cast<AffineBinaryOpExpr>(e).getLHS(), st.map.getNumDims(), st.operands);
            }
          if (!m)
            plain[d] = forms.ofExpr(e, st.map.getNumDims(), st.operands);
        } else {
          Operation *def = st.operands[d].getDefiningOp();
          if (def && isa<arith::RemUIOp, arith::RemSIOp>(def))
            if (auto k = def->getOperand(1).getDefiningOp<arith::ConstantIndexOp>()) {
              m = k.value();
              in = forms.of(def->getOperand(0));
            }
          if (!m)
            plain[d] = forms.of(st.operands[d]);
        }
        if (m) {
          if (modDim >= 0 || !in || m <= 0) {
            whyA = "C's address is not one dimension (affine) mod M beside an affine one";
            return false;
          }
          modDim = (int)d;
          modulus = m;
          inner = in;
        }
      }
      if (modDim < 0 || !plain[1 - modDim]) {
        whyA = "C's address is not one dimension (affine) mod M beside an affine one";
        return false;
      }
      const unsigned pI = levelOf[0];
      for (unsigned p = 0; p < 3; ++p)
        if (p != pI && inner->coefficient[p] != 0) {
          whyA = "the dimension mod M reads another loop than I's";
          return false;
        }
      const __int128 cI = inner->coefficient[pI];
      const __int128 b0 = (__int128)inner->constant + cI * lower[0];
      const __int128 low = b0 + std::min<__int128>(0, cI * (extent[0] - 1));
      if (low < 0) {
        whyA = "the dividend of the remainder may be negative";
        return false;
      }
      if (extent[0] != modulus || modulus > type[2].getDimSize(modDim)) {
        whyA = "I runs " + std::to_string(extent[0]) + " times and the modulus is " + std::to_string(modulus) +
               ": no bijection onto the rows of C";
        return false;
      }
      const __int128 M = modulus;
      const __int128 a = ((cI % M) + M) % M, b = ((b0 % M) + M) % M;
      // The inverse of a modulo M (extended Euclid), when gcd(a, M) = 1.
      __int128 r0 = M, r1 = a, t0 = 0, t1 = 1;
      while (r1 != 0) {
        __int128 q = r0 / r1, r2 = r0 - q * r1, t2 = t0 - q * t1;
        r0 = r1, r1 = r2, t0 = t1, t1 = t2;
      }
      if (r0 != 1) {
        whyA = "the multiplier and the modulus are not coprime: (a i + b) mod M is no bijection";
        return false;
      }
      const __int128 inv = ((t0 % M) + M) % M, cc = (M - (inv * b) % M) % M;
      for (__int128 y = 0; y < M; ++y) {
        const __int128 phi = (a * y + b) % M;
        if ((inv * phi + cc) % M != y) {
          whyA = "the closed-form inverse does not invert the address";
          return false;
        }
      }
      std::array<int64_t, 2> cJ;
      int64_t baseJ;
      if (!overRoles(2, *plain[1 - modDim], cJ, baseJ) || cJ[0] != 0 || cJ[1] == 0 ||
          !inside(2, cJ, baseJ, type[2].getDimSize(1 - modDim))) {
        whyA = "C's other dimension is no affine form of J inside C";
        return false;
      }
      SmallVector<DrivenOperand::DrivenGather, 2> packA, packB;
      if (!packOf(0, packA, whyA) || !packOf(1, packB, whyA))
        return false;
      for (DrivenOperand::DrivenGather &one : packA) {
        if (one.coefficient[0] == 0)
          continue;
        // y_I = inv(m): the row of A_packed is C's row m.
        one.modScale = one.coefficient[0];
        one.coefficient[0] = 0;
        one.modulus = modulus;
        one.modCoefficient = {(int64_t)inv, 0};
        one.modBase = (int64_t)cc;
      }
      out.inverse = true;
      out.operands[0].pack = std::move(packA);
      out.operands[1].pack = std::move(packB);
      for (unsigned x = 0; x < 2; ++x) {
        out.operands[x].dimensions.push_back({0, 1, 0});
        out.operands[x].dimensions.push_back({1, 1, 0});
      }
      for (unsigned d = 0; d < 2; ++d)
        out.operands[2].dimensions.push_back((int)d == modDim ? DrivenDimension{0, 1, 0}
                                                              : DrivenDimension{1, cJ[1], baseJ});
      out.summary = "inverse: C's rows (" + std::to_string((long long)a) + " i + " + std::to_string((long long)b) +
                    ") mod " + std::to_string(modulus) + ", a bijection, inverted in closed form (" +
                    std::to_string((long long)inv) + " m + " + std::to_string((long long)cc) + ") mod " +
                    std::to_string(modulus) + "; A packed by the inverse, C written as a view";
      return true;
    };

    // Track B: the slice of the nest that computes C's indices.
    std::string whyB;
    bool readsTable = false;
    Operation *anchorOp = anchor;
    llvm::SmallPtrSet<Operation *, 16> inSlice;
    auto sliceOk = [&]() -> bool {
      if (!sameIndex(*c, st)) {
        whyB = "the update reads C at other index values than it writes";
        return false;
      }
      SmallVector<Value, 8> work(st.operands.begin(), st.operands.end());
      while (!work.empty()) {
        Value v = work.pop_back_val();
        if (auto arg = dyn_cast<BlockArgument>(v)) {
          if (at.pointwise && v == counters[levelOf[2]])
            continue; // exp/k-scatter: C's address may read K too
          if (anchorOp->isAncestor(arg.getOwner()->getParentOp()) && v != counters[levelOf[0]] &&
              v != counters[levelOf[1]]) {
            whyB = "C's address reads the loop of K or a value a loop carries";
            return false;
          }
          continue;
        }
        Operation *def = v.getDefiningOp();
        if (!anchorOp->isAncestor(def) || !inSlice.insert(def).second)
          continue;
        if (def->getNumRegions() != 0) {
          whyB = "C's address is computed by an operation with regions";
          return false;
        }
        if (isa<memref::LoadOp, affine::AffineLoadOp>(def)) {
          std::optional<Access> t = accessOf(def);
          auto tableType = t ? dyn_cast<MemRefType>(t->memref.getType()) : MemRefType();
          bool readOnly = t && isa<BlockArgument>(t->memref) && !anchorOp->isAncestor(
                              cast<BlockArgument>(t->memref).getOwner()->getParentOp());
          for (Operation *user : t ? t->memref.getUsers() : Value().getUsers())
            readOnly = readOnly && isa<memref::LoadOp, affine::AffineLoadOp>(user);
          if (!readOnly || !tableType || !tableType.hasStaticShape() || !tableType.getLayout().isIdentity() ||
              !tableType.getElementType().isSignlessIntOrIndex() || t->memref == access[0].memref ||
              t->memref == access[1].memref || t->memref == access[2].memref) {
            whyB = "C's address loads from a memref that is no read-only integer table argument of static shape";
            return false;
          }
          readsTable = true;
          work.append(t->operands.begin(), t->operands.end());
          continue;
        }
        if (!isa<arith::ArithDialect>(def->getDialect()) && !isa<affine::AffineApplyOp>(def)) {
          whyB = std::string("C's address uses ") + def->getName().getStringRef().str() +
                 ", which the scatter-add does not re-emit";
          return false;
        }
        work.append(def->getOperands().begin(), def->getOperands().end());
      }
      return true;
    };
    const bool sliceRead = sliceOk();
    const bool needScatter =
        at.pointwise || at.outputMayCollide || at.outputGathered || (sliceRead && readsTable);
    if (!needScatter && trackA())
      return out;
    if (needScatter) {
      if (!sliceRead)
        return refuse("the scatter-add: " + whyB);
      if (indexWidth != 64)
        return refuse("the scatter-add re-emits 64-bit index arithmetic, and the program's index has " +
                      std::to_string(indexWidth) + " bits");
      SmallVector<DrivenOperand::DrivenGather, 2> packA, packB;
      if (!packOf(0, packA, whyB) || !packOf(1, packB, whyB))
        return refuse("the scatter-add: " + whyB);
      out.scatter = true;
      out.operands[0].pack = std::move(packA);
      out.operands[1].pack = std::move(packB);
      for (unsigned x = 0; x < 2; ++x) {
        out.operands[x].dimensions.push_back({0, 1, 0});
        out.operands[x].dimensions.push_back({1, 1, 0});
      }
      for (Operation *op : inSlice)
        if (std::optional<Access> t = isa<memref::LoadOp, affine::AffineLoadOp>(op) ? accessOf(op) : std::nullopt)
          if (!llvm::is_contained(out.gatherTables, t->memref))
            out.gatherTables.push_back(t->memref);
      out.scatterSource.store = st.op;
      anchorOp->walk<WalkOrder::PreOrder>([&](Operation *op) {
        if (inSlice.contains(op))
          out.scatterSource.slice.push_back(op);
      });
      out.scatterSource.counterI = counters[levelOf[0]];
      out.scatterSource.counterJ = counters[levelOf[1]];
      out.scatterSource.lowerI = lower[0];
      out.scatterSource.lowerJ = lower[1];
      if (at.pointwise) {
        out.scatterSource.products = true;
        out.scatterSource.counterK = counters[levelOf[2]];
        out.scatterSource.lowerK = lower[2];
      }
      out.summary = std::string(at.pointwise ? "product scatter-add: every product A[i][k] * B[k][j] by a K = 1 "
                                               "GEMM per k, C's address of (i, j, k) re-emitted at run time"
                                             : "scatter-add: C's address re-emitted at run time") +
                    (readsTable ? " through read-only tables" : "") +
                    (at.outputMayCollide ? ", with collisions" : "") +
                    ", every index checked before a write, a two-layer inverse map (bucket offsets, "
                    "sources sorted by cell of C), each cell of C written once" +
                    (gatherValues.empty() ? "" : "; A or B packed by its gather");
      return out;
    }
  }

  // ---------------------------------------------------------------------------------
  // Tables: the nest's addresses at every iteration of its static domain.
  // ---------------------------------------------------------------------------------
  if (indexWidth != 64)
    return refuse("the tables evaluate 64-bit index arithmetic, and the program's index has " +
                  std::to_string(indexWidth) + " bits");
  std::optional<int64_t> mn = llvm::checkedMul(extent[0], extent[1]);
  std::optional<int64_t> iterations = mn ? llvm::checkedMul(*mn, extent[2]) : std::nullopt;
  if (!iterations || *iterations > tableBudget)
    return refuse("the domain has more than " + std::to_string(tableBudget) +
                  " iterations, the most the tables are built for at compile time");
  Evaluator evaluator(counters, anchor, carriedForms);
  std::array<const Access *, 4> evaluated = {&access[0], &access[1], &access[2], &*c};
  static const char *const accessName[] = {"the address of A", "the address of B", "the address of C (stored)",
                                           "the address of C (read)"};
  for (unsigned e = 0; e < 4; ++e)
    for (Value operand : evaluated[e]->operands)
      if (failed(evaluator.admit(operand, accessName[e], why)))
        return refuse("");
  // Row-major element strides of each operand.
  std::array<SmallVector<int64_t, 4>, 3> stride;
  for (unsigned x = 0; x < 3; ++x) {
    const int64_t rank = type[x].getRank();
    stride[x].assign(rank, 1);
    for (int64_t d = rank - 2; d >= 0; --d) {
      std::optional<int64_t> s = llvm::checkedMul(stride[x][d + 1], type[x].getDimSize(d + 1));
      if (!s)
        return refuse(std::string("the strides of ") + kOperandName[x] + " overflow 64-bit arithmetic");
      stride[x][d] = *s;
    }
  }
  // The element offset an access reads at the current iteration, inside its memref, or nullopt.
  SmallVector<int64_t, 4> indexValues;
  auto elementOffset = [&](unsigned e, unsigned x, ArrayRef<int64_t> point) -> std::optional<int64_t> {
    const Access &a = *evaluated[e];
    indexValues.clear();
    if (a.map) {
      for (AffineExpr expr : a.map.getResults()) {
        // The access's map, over the evaluated operands.
        std::function<std::optional<int64_t>(AffineExpr)> eval = [&](AffineExpr ex) -> std::optional<int64_t> {
          if (auto dim = dyn_cast<AffineDimExpr>(ex))
            return evaluator.valueOf(a.operands[dim.getPosition()]);
          if (auto symbol = dyn_cast<AffineSymbolExpr>(ex))
            return evaluator.valueOf(a.operands[a.map.getNumDims() + symbol.getPosition()]);
          if (auto constant = dyn_cast<AffineConstantExpr>(ex))
            return constant.getValue();
          auto binary = cast<AffineBinaryOpExpr>(ex);
          std::optional<int64_t> l = eval(binary.getLHS()), r = eval(binary.getRHS());
          if (!l || !r)
            return std::nullopt;
          switch (ex.getKind()) {
          case AffineExprKind::Add:
            return llvm::checkedAdd(*l, *r);
          case AffineExprKind::Mul:
            return llvm::checkedMul(*l, *r);
          case AffineExprKind::FloorDiv:
            return *r > 0 ? floorDivision(*l, *r) : std::nullopt;
          case AffineExprKind::CeilDiv:
            return *r > 0 ? ceilDivision(*l, *r) : std::nullopt;
          case AffineExprKind::Mod: {
            if (*r <= 0)
              return std::nullopt;
            int64_t m = *l % *r;
            return m < 0 ? m + *r : m;
          }
          default:
            return std::nullopt;
          }
        };
        std::optional<int64_t> v = eval(expr);
        if (!v)
          return std::nullopt;
        indexValues.push_back(*v);
      }
    } else {
      for (Value operand : a.operands)
        indexValues.push_back(evaluator.valueOf(operand));
    }
    if ((int64_t)indexValues.size() != type[x].getRank())
      return std::nullopt;
    int64_t offset = 0;
    for (unsigned d = 0; d < indexValues.size(); ++d) {
      if (indexValues[d] < 0 || indexValues[d] >= type[x].getDimSize(d)) {
        why = std::string(kOperandName[x]) + " is read or written out of bounds along dimension " +
              std::to_string(d) + " at the iteration (" + Evaluator::pointText(point) + ")";
        return std::nullopt;
      }
      offset += indexValues[d] * stride[x][d]; // within the static shape: no overflow
    }
    return offset;
  };
  // The record's closed form of operand x, where it proves one that is affine in every
  // dimension: the tables must agree with it. (A form that is not affine, as (5 i) mod 16, is
  // the research's; the tables are the nest's own arithmetic, evaluated, and stand alone.)
  std::array<std::optional<SmallVector<Form, 2>>, 3> closed;
  for (unsigned x = 0; x < 3; ++x) {
    if (!proved(x))
      continue;
    SmallVector<Form, 2> list;
    bool all = true;
    for (unsigned d = 0; d < (unsigned)type[x].getRank() && all; ++d) {
      Form form;
      all = succeeded(recordForm(x, d, form));
      list.push_back(form);
    }
    if (all)
      closed[x] = list;
  }
  std::array<SmallVector<int64_t>, 3> table;
  table[0].assign(extent[0] * extent[2], -1);
  table[1].assign(extent[2] * extent[1], -1);
  table[2].assign(extent[0] * extent[1], -1);
  std::array<int64_t, 3> point{};
  for (point[0] = band[0].lower; point[0] < band[0].upper; ++point[0])
    for (point[1] = band[1].lower; point[1] < band[1].upper; ++point[1])
      for (point[2] = band[2].lower; point[2] < band[2].upper; ++point[2]) {
        std::string failure;
        if (!evaluator.run(point, failure))
          return refuse(failure);
        // The forward map: the iteration's coordinates, each a counter from its lower bound.
        std::array<int64_t, 3> y;
        for (unsigned a = 0; a < 3; ++a)
          y[a] = point[levelOf[a]] - lower[a];
        std::array<std::optional<int64_t>, 4> offsets;
        for (unsigned e = 0; e < 4; ++e) {
          offsets[e] = elementOffset(e, e < 3 ? e : 2, point);
          if (!offsets[e])
            return refuse(why.empty() ? std::string(accessName[e]) + " has no value at the iteration (" +
                                            Evaluator::pointText(point) + ")"
                                      : "");
        }
        if (*offsets[2] != *offsets[3])
          return refuse("the update does not read the cell of C it writes, at the iteration (" +
                        Evaluator::pointText(point) + ")");
        for (unsigned x = 0; x < 3; ++x) {
          const unsigned row = kRolesOf[x][0], column = kRolesOf[x][1];
          int64_t &slot = table[x][y[row] * extent[column] + y[column]];
          if (slot < 0)
            slot = *offsets[x];
          else if (slot != *offsets[x])
            return refuse(std::string("the address of ") + kOperandName[x] + " depends on " +
                          kAxisName[3 - row - column] + ", the coordinate it does not read (iteration (" +
                          Evaluator::pointText(point) + "))");
          if (closed[x]) {
            int64_t expected = 0;
            for (unsigned d = 0; d < (unsigned)type[x].getRank(); ++d) {
              const Form &form = (*closed[x])[d];
              int64_t index = form.constant;
              for (unsigned p = 0; p < 3; ++p)
                index += form.coefficient[p] * point[p];
              expected += index * stride[x][d];
            }
            if (expected != *offsets[x])
              return refuse(std::string("the record's closed form of ") + kOperandName[x] +
                            " is not the nest's address at the iteration (" + Evaluator::pointText(point) + ")");
          }
        }
      }
  // No two cells of C share an address: each output is one cell, written by its own sum.
  {
    llvm::DenseMap<int64_t, int64_t> owner;
    for (int64_t cell = 0; cell < (int64_t)table[2].size(); ++cell) {
      auto [it, inserted] = owner.try_emplace(table[2][cell], cell);
      if (!inserted)
        return refuse("two cells (I, J) of C, (" + std::to_string(it->second / extent[1]) + ", " +
                      std::to_string(it->second % extent[1]) + ") and (" + std::to_string(cell / extent[1]) + ", " +
                      std::to_string(cell % extent[1]) + "), share the address " + std::to_string(table[2][cell]));
    }
  }
  out.tables = true;
  out.iterations = *iterations;
  for (unsigned x = 0; x < 3; ++x)
    out.operands[x].table = std::move(table[x]);
  out.summary = "tables: the nest's own addresses at its " + std::to_string(*iterations) +
                " iterations, A one per (I, K), B one per (K, J), C one per (I, J) and one to one; each (I, J, K) "
                "is one iteration";
  return out;
}
} // namespace
