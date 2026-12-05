//===- MatmulTileLowering.cpp - What the GEMM lowerings share --------------===//
//
// The alias gate, an operand's view, an operand gathered through a table, the hardware
// plan's tiles, their emission and the write-back: see Systolic/MatmulTileLowering.h. The
// alias gate, the operand's view and the offsets of a view were the legacy frontend's pass's
// own (that pass is removed); the plan, the tiles and the write-back were written out once in
// the dense lowering and once in the lowering from records; the tables were the lowering
// from records' own.
//
//===----------------------------------------------------------------------===//

#include "Systolic/MatmulTileLowering.h"

#include "Systolic/LogicalBox.h"
#include "Systolic/SystolicOps.h"

#include "mlir/Dialect/Affine/IR/AffineOps.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/Bufferization/IR/Bufferization.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/Dialect/Tensor/IR/Tensor.h"
#include "mlir/IR/IRMapping.h"
#include "mlir/IR/SymbolTable.h"
#include "mlir/Interfaces/FunctionInterfaces.h"
#include "mlir/Interfaces/ViewLikeInterface.h"

#include "llvm/ADT/StringExtras.h"
#include "llvm/Support/CheckedArithmetic.h"

#include <functional>

using namespace mlir;
using namespace mlir::systolic;

/// A function argument the function declares restrict (C `restrict`,
/// llvm.noalias): nothing else the function sees overlaps the memory it
/// writes through it.
static bool isNoAliasArgument(Value memref) {
  auto arg = dyn_cast<BlockArgument>(memref);
  if (!arg || !arg.getOwner()->isEntryBlock())
    return false;
  auto fn = dyn_cast<FunctionOpInterface>(arg.getOwner()->getParentOp());
  return fn && fn.getArgAttr(arg.getArgNumber(),
                             LLVM::LLVMDialect::getNoAliasAttrName());
}

static bool isFreshAllocation(Value memref) {
  return memref.getDefiningOp<memref::AllocOp>() ||
         memref.getDefiningOp<memref::AllocaOp>();
}

/// The buffer a memref is a view of (through subview, cast, reshapes, ...).
static Value getViewRoot(Value memref) {
  while (auto view = memref.getDefiningOp<ViewLikeOpInterface>())
    memref = view.getViewSource();
  return memref;
}

bool mlir::systolic::provablyDisjointFromOutput(Value input, Value output,
                                                bool assumeNoAlias) {
  if (input == output)
    return false;
  if (assumeNoAlias)
    return true;
  Value inputRoot = getViewRoot(input);
  Value outputRoot = getViewRoot(output);
  if (inputRoot == outputRoot)
    return false;
  if (isFreshAllocation(inputRoot) || isFreshAllocation(outputRoot))
    return true;
  return isNoAliasArgument(outputRoot) || isNoAliasArgument(inputRoot);
}

/// `expr` (over `symbols`, no dims) plus `constant`, as index arithmetic at
/// the builder's point: the run-time offset of a view dimension. A bare
/// symbol with no constant is the symbol's value itself.
static Value materializeOffset(OpBuilder &builder, Location loc,
                               AffineExpr expr, ArrayRef<Value> symbols,
                               int64_t constant) {
  std::function<Value(AffineExpr)> build = [&](AffineExpr e) -> Value {
    if (auto c = dyn_cast<AffineConstantExpr>(e))
      return arith::ConstantIndexOp::create(builder, loc, c.getValue());
    if (auto sym = dyn_cast<AffineSymbolExpr>(e))
      return symbols[sym.getPosition()];
    auto bin = cast<AffineBinaryOpExpr>(e);
    Value lhs = build(bin.getLHS()), rhs = build(bin.getRHS());
    switch (e.getKind()) {
    case AffineExprKind::Add:
      return arith::AddIOp::create(builder, loc, lhs, rhs);
    case AffineExprKind::Mul:
      return arith::MulIOp::create(builder, loc, lhs, rhs);
    default:
      // separateSymbols refuses floordiv, ceildiv and mod. Not
      // llvm_unreachable: in a build without assertions that is undefined
      // behaviour, which once lowered s0 floordiv 2 as s0 * 2.
      llvm::report_fatal_error(
          "materializeOffset: a symbolic offset that is not a sum of products");
    }
  };
  Value v = build(expr);
  if (constant != 0)
    v = arith::AddIOp::create(
        builder, loc, v, arith::ConstantIndexOp::create(builder, loc, constant));
  return v;
}

SmallVector<Value, 2> mlir::systolic::emitBatchLoops(OpBuilder &builder, Location loc,
                                                     ArrayRef<std::array<int64_t, 3>> bounds) {
  SmallVector<Value, 2> counters;
  for (const std::array<int64_t, 3> &one : bounds) {
    auto loop = affine::AffineForOp::create(builder, loc, one[0], one[1], one[2]);
    counters.push_back(loop.getInductionVar());
    builder.setInsertionPointToStart(loop.getBody());
  }
  return counters;
}

Value mlir::systolic::materializeOperandView(
    OpBuilder &builder, Location loc, const LogicalOperand &operand,
    ArrayRef<Value> batchIVs, ArrayRef<unsigned> batchLoops,
    llvm::DenseMap<AffineMap, Value> &applies) {
  if (operand.isWholeMemref())
    return operand.memref;
  auto sourceTy = cast<MemRefType>(operand.memref.getType());
  if (operand.explicitView) {
    MLIRContext *ctx = builder.getContext();
    OpFoldResult offset = builder.getIndexAttr(operand.elementOffset);
    int64_t layoutOffset = operand.elementOffset;
    AffineExpr expr = getAffineConstantExpr(operand.elementOffset, ctx);
    bool batched = false;
    for (auto [j, s] : llvm::enumerate(batchLoops)) {
      const int64_t coefficient =
          s < operand.elementBatchCoefficients.size()
              ? operand.elementBatchCoefficients[s]
              : 0;
      if (coefficient == 0)
        continue;
      expr = expr + getAffineDimExpr(j, ctx) * coefficient;
      batched = true;
    }
    if (batched) {
      AffineMap map = AffineMap::get(batchIVs.size(), /*symbolCount=*/0, expr);
      Value &index = applies[map];
      if (!index)
        index = affine::AffineApplyOp::create(builder, loc, map, batchIVs)
                    .getResult();
      offset = index;
      layoutOffset = ShapedType::kDynamic;
    }
    // The symbols' terms on the element offset: per dimension with a
    // run-time offset, its term times the memref's row-major stride.
    if (operand.hasSymbolicOffsets()) {
      SmallVector<int64_t> rowMajor(sourceTy.getRank(), 1);
      for (int64_t d = sourceTy.getRank() - 2; d >= 0; --d)
        rowMajor[d] = rowMajor[d + 1] * sourceTy.getDimSize(d + 1);
      Value sum = batched ? cast<Value>(offset)
                          : arith::ConstantIndexOp::create(
                                builder, loc, operand.elementOffset);
      for (int64_t d = 0; d < sourceTy.getRank(); ++d) {
        if (!operand.hasSymbolicOffset(d))
          continue;
        Value term = materializeOffset(builder, loc,
                                       operand.symbolic.getResult(d),
                                       operand.symbols, /*constant=*/0);
        if (rowMajor[d] != 1)
          term = arith::MulIOp::create(
              builder, loc, term,
              arith::ConstantIndexOp::create(builder, loc, rowMajor[d]));
        sum = arith::AddIOp::create(builder, loc, sum, term);
      }
      offset = sum;
      layoutOffset = ShapedType::kDynamic;
    }
    SmallVector<int64_t> viewShape(operand.shape.begin(), operand.shape.end());
    SmallVector<int64_t> viewStrides(operand.elementStrides.begin(),
                                     operand.elementStrides.end());
    auto viewTy = MemRefType::get(
        viewShape, sourceTy.getElementType(),
        StridedLayoutAttr::get(ctx, layoutOffset, viewStrides),
        sourceTy.getMemorySpace());
    SmallVector<OpFoldResult> sizes, strides;
    for (unsigned r = 0; r < 2; ++r) {
      sizes.push_back(builder.getIndexAttr(viewShape[r]));
      strides.push_back(builder.getIndexAttr(viewStrides[r]));
    }
    return memref::ReinterpretCastOp::create(builder, loc, viewTy,
                                             operand.memref, offset, sizes,
                                             strides);
  }
  // The subview keeps the role dimensions (in memref order), drops the rest.
  SmallVector<int64_t> keptShape;
  SmallVector<int> kept;
  for (int64_t d = 0; d < sourceTy.getRank(); ++d)
    if (d == operand.roleDim[0] || d == operand.roleDim[1]) {
      kept.push_back(d);
      keptShape.push_back(operand.sizes[d]);
    }
  SmallVector<OpFoldResult> offsets, sizes, strides;
  for (int64_t d = 0; d < sourceTy.getRank(); ++d) {
    offsets.push_back(builder.getIndexAttr(operand.offsets[d]));
    sizes.push_back(builder.getIndexAttr(operand.sizes[d]));
    strides.push_back(builder.getIndexAttr(operand.strides[d]));
  }
  for (int64_t d = 0; d < sourceTy.getRank(); ++d) {
    if (size_t(d) >= operand.batchCoefficients.size())
      continue;
    AffineExpr expr =
        getAffineConstantExpr(operand.offsets[d], builder.getContext());
    bool batched = false;
    for (auto [j, s] : llvm::enumerate(batchLoops)) {
      const int64_t coefficient = operand.batchCoefficients[d][s];
      if (coefficient == 0)
        continue;
      expr = expr + getAffineDimExpr(j, builder.getContext()) * coefficient;
      batched = true;
    }
    if (!batched)
      continue;
    // One dimension per batch loop, whether or not this offset uses it (the
    // map's dimension count must match the operands).
    // Operands that read the batch coordinate through the same expression
    // share one index (the batch loops' counters are the same values).
    AffineMap map = AffineMap::get(batchIVs.size(), /*symbolCount=*/0, expr);
    Value &index = applies[map];
    if (!index)
      index =
          affine::AffineApplyOp::create(builder, loc, map, batchIVs).getResult();
    offsets[d] = index;
  }
  // A dimension the nest's symbols offset: the static offset (or the batch
  // terms' affine.apply, which already holds it) plus the symbols' term,
  // as index arithmetic -- a dynamic offset of the subview (a bare symbol
  // with no static part is the symbol's value itself).
  for (int64_t d = 0; d < sourceTy.getRank(); ++d) {
    if (!operand.hasSymbolicOffset(d))
      continue;
    AffineExpr expr = operand.symbolic.getResult(d);
    if (auto base = dyn_cast<Value>(offsets[d])) {
      Value term = materializeOffset(builder, loc, expr, operand.symbols,
                                     /*constant=*/0);
      offsets[d] = arith::AddIOp::create(builder, loc, base, term).getResult();
    } else {
      offsets[d] = materializeOffset(builder, loc, expr, operand.symbols,
                                     operand.offsets[d]);
    }
  }
  MemRefType subviewTy = memref::SubViewOp::inferRankReducedResultType(
      keptShape, sourceTy, offsets, sizes, strides);
  Value view = memref::SubViewOp::create(builder, loc, subviewTy,
                                         operand.memref, offsets, sizes,
                                         strides);
  // The roles in the other order: swap the two dimensions.
  if (operand.isTransposed()) {
    AffineMap swap = AffineMap::getPermutationMap(ArrayRef<unsigned>{1, 0},
                                                  builder.getContext());
    view = memref::TransposeOp::create(builder, loc, view,
                                       AffineMapAttr::get(swap));
  }
  // A role the operand has no dimension for: a unit dimension in its place
  // (both roles: an operand of batch dimensions only, a rank-0 view, becomes
  // the 1 x 1 matrix).
  if (kept.size() < 2) {
    SmallVector<int64_t> shape(operand.shape.begin(), operand.shape.end());
    SmallVector<ReassociationIndices> reassociation;
    if (kept.size() == 1)
      reassociation.push_back(ReassociationIndices{0, 1});
    view = memref::ExpandShapeOp::create(builder, loc, shape, view,
                                         reassociation);
  }
  return view;
}

LogicalResult mlir::systolic::planMatmulTiles(
    Operation *anchor, int64_t M, int64_t N, int64_t K,
    const SystolicFleet &fleet, double sharedReadBytesPerCycle,
    StringRef costModel, StringRef operandPath,
    std::optional<SystolicTilePlan> &plan, SmallVectorImpl<LogicalBox> &boxes,
    std::string &why, bool &hardError) {
  if (!fleet.resources.empty()) {
    SystolicOptimizerOptions options;
    options.sharedReadBytesPerCycle = sharedReadBytesPerCycle;
    if (!parseCostModelVersion(costModel, options.costModel) ||
        (operandPath != "v1" && operandPath != "v2")) {
      why = "cost-model and operand-path must each be v1 or v2";
      hardError = true;
      return failure();
    }
    options.beatWideOperandPath = operandPath == "v2";
    FailureOr<SystolicTilePlan> planned =
        planSystolicMatmul(anchor, M, N, K, fleet, options);
    if (failed(planned)) {
      hardError = true;
      return failure();
    }
    plan = std::move(*planned);
    for (const SystolicTileBlock &block : plan->blocks)
      for (const SystolicTileInvocation &inv : block.invocations) {
        LogicalBox box;
        box.lower = {block.row, block.column, inv.k0};
        box.extent = {block.m, block.n, inv.k};
        boxes.push_back(box);
      }
  } else {
    LogicalBox whole;
    whole.extent = {M, N, K};
    boxes.push_back(whole);
  }
  return success();
}

LogicalResult mlir::systolic::planMatmulTiles(
    Operation *anchor, int64_t M, int64_t N, int64_t K,
    const SystolicFleet &fleet, double sharedReadBytesPerCycle,
    StringRef costModel, StringRef operandPath,
    std::optional<SystolicTilePlan> &plan, size_t &regions, std::string &why,
    bool &hardError) {
  SmallVector<LogicalBox> boxes;
  if (failed(planMatmulTiles(anchor, M, N, K, fleet, sharedReadBytesPerCycle,
                             costModel, operandPath, plan, boxes, why,
                             hardError)))
    return failure();
  // The tiles are an exact partition of the box: inside it, pairwise disjoint, and as many
  // points as it has (a domain counted from 0 along I, J and K).
  {
    const std::array<int64_t, 3> extent{M, N, K};
    std::optional<int64_t> volume = int64_t(0);
    for (auto [b, box] : llvm::enumerate(boxes)) {
      for (unsigned a = 0; a < 3; ++a)
        if (box.lower[a] < 0 || box.extent[a] <= 0 || box.lower[a] + box.extent[a] > extent[a]) {
          why = "the partition is not exact: a tile leaves the box";
          return failure();
        }
      for (unsigned o = 0; o < b; ++o) {
        bool apart = false;
        for (unsigned a = 0; a < 3; ++a)
          apart = apart || boxes[o].lower[a] + boxes[o].extent[a] <= box.lower[a] ||
                  box.lower[a] + box.extent[a] <= boxes[o].lower[a];
        if (!apart) {
          why = "the partition is not exact: two tiles overlap";
          return failure();
        }
      }
      std::optional<int64_t> v = llvm::checkedMul(box.extent[0], box.extent[1]);
      v = v ? llvm::checkedMul(*v, box.extent[2]) : std::nullopt;
      volume = volume && v ? llvm::checkedAdd(*volume, *v) : std::nullopt;
    }
    std::optional<int64_t> whole = llvm::checkedMul(M, N);
    whole = whole ? llvm::checkedMul(*whole, K) : std::nullopt;
    if (!volume || !whole || *volume != *whole) {
      why = "the partition is not exact: the tiles do not cover the box";
      return failure();
    }
  }
  regions = boxes.size();
  return success();
}

Value mlir::systolic::emitMatmulTiles(
    OpBuilder &builder, Location loc, Value aTensor, Value bTensor,
    Value cTensor, int64_t M, int64_t N, int64_t K,
    const std::optional<SystolicTilePlan> &plan, const SystolicFleet &fleet,
    int64_t &nextGemmIndex) {
  if (plan)
    return emitSystolicTilePlan(builder, loc, aTensor, bTensor, cTensor, *plan,
                                fleet, nextGemmIndex++);
  return MatmulTileOp::create(
      builder, loc, cTensor.getType(), aTensor, bTensor, cTensor,
      builder.getI64IntegerAttr(M), builder.getI64IntegerAttr(N),
      builder.getI64IntegerAttr(K), /*device=*/FlatSymbolRefAttr(),
      /*est_cycles=*/IntegerAttr(), /*start_cycle=*/IntegerAttr());
}

void mlir::systolic::writeBackMatmulResult(OpBuilder &builder, Location loc,
                                           Value result, Value destination) {
  auto writeBack = bufferization::MaterializeInDestinationOp::create(
      builder, loc, result, destination);
  writeBack.setRestrict(true);
  writeBack.setWritable(true);
}

/// matrix[r][c] = the operand's element at the offset table[r][c] (the gather), or the
/// reverse (the scatter): two affine.for over the rows and the columns, the offset an i64
/// of the table cast to index, the operand read or written as a flat buffer.
static void copyByTable(OpBuilder &builder, Location loc, Value table, Value flat,
                        Value matrix, std::array<int64_t, 2> shape, bool scatter) {
  auto rows = affine::AffineForOp::create(builder, loc, 0, shape[0], 1);
  OpBuilder::InsertionGuard guard(builder);
  builder.setInsertionPointToStart(rows.getBody());
  auto columns = affine::AffineForOp::create(builder, loc, 0, shape[1], 1);
  builder.setInsertionPointToStart(columns.getBody());
  SmallVector<Value, 2> rc{rows.getInductionVar(), columns.getInductionVar()};
  Value offset64 = affine::AffineLoadOp::create(builder, loc, table, rc);
  Value offset = arith::IndexCastOp::create(builder, loc, builder.getIndexType(), offset64);
  if (!scatter) {
    Value v = memref::LoadOp::create(builder, loc, flat, ValueRange{offset});
    affine::AffineStoreOp::create(builder, loc, v, matrix, rc);
  } else {
    Value v = affine::AffineLoadOp::create(builder, loc, matrix, rc);
    memref::StoreOp::create(builder, loc, v, flat, ValueRange{offset});
  }
}

TableOperands mlir::systolic::materializeTableOperands(
    OpBuilder &builder, Location loc, ModuleOp module, StringRef label,
    const std::array<TableOperand, 3> &operands, Type elementType) {
  auto symbolName = [&](StringRef base) {
    std::string name = base.str();
    for (unsigned n = 1; SymbolTable::lookupSymbolIn(module, name); ++n)
      name = base.str() + "_" + std::to_string(n);
    return name;
  };
  std::string stem = ("__nest_table_" + label).str();
  for (char &ch : stem)
    if (!llvm::isAlnum(ch) && ch != '_')
      ch = '_';
  std::array<Value, 3> table, flat, matrix;
  static const char *const kName[] = {"A", "B", "C"};
  for (unsigned x = 0; x < 3; ++x) {
    auto tableTy = MemRefType::get(operands[x].shape, builder.getI64Type());
    auto values = DenseElementsAttr::get(RankedTensorType::get(operands[x].shape, builder.getI64Type()),
                                         ArrayRef<int64_t>(operands[x].table));
    std::string name = symbolName(stem + "_" + kName[x]);
    {
      OpBuilder::InsertionGuard guard(builder);
      builder.setInsertionPointToStart(module.getBody());
      memref::GlobalOp::create(builder, loc, name, builder.getStringAttr("private"), tableTy,
                               values, /*constant=*/true, /*alignment=*/IntegerAttr());
    }
    table[x] = memref::GetGlobalOp::create(builder, loc, tableTy, name);
    auto memTy = cast<MemRefType>(operands[x].memref.getType());
    const int64_t elements = memTy.getNumElements();
    auto flatTy = MemRefType::get({elements}, elementType);
    flat[x] = memref::ReinterpretCastOp::create(
        builder, loc, flatTy, operands[x].memref, /*offset=*/builder.getIndexAttr(0),
        ArrayRef<OpFoldResult>{builder.getIndexAttr(elements)},
        ArrayRef<OpFoldResult>{builder.getIndexAttr(1)});
    matrix[x] = memref::AllocOp::create(builder, loc, MemRefType::get(operands[x].shape, elementType));
  }
  // matrix[x][r][c] = operand x at table[x][r][c].
  for (unsigned x = 0; x < 3; ++x)
    copyByTable(builder, loc, table[x], flat[x], matrix[x], operands[x].shape, /*scatter=*/false);
  TableOperands made;
  made.matrix = matrix;
  made.table = table;
  made.flat = flat;
  for (unsigned x = 0; x < 3; ++x)
    made.shape[x] = operands[x].shape;
  return made;
}

void mlir::systolic::scatterTableResult(OpBuilder &builder, Location loc,
                                        const TableOperands &tables) {
  copyByTable(builder, loc, tables.table[2], tables.flat[2], tables.matrix[2], tables.shape[2],
              /*scatter=*/true);
}

Value mlir::systolic::materializeGatherPack(OpBuilder &builder, Location loc, Value source,
                                            ArrayRef<GatherPackDimension> dimensions,
                                            std::array<int64_t, 2> shape, Type elementType) {
  Value matrix = memref::AllocOp::create(builder, loc, MemRefType::get(shape, elementType));
  auto rows = affine::AffineForOp::create(builder, loc, 0, shape[0], 1);
  OpBuilder::InsertionGuard guard(builder);
  builder.setInsertionPointToStart(rows.getBody());
  auto columns = affine::AffineForOp::create(builder, loc, 0, shape[1], 1);
  builder.setInsertionPointToStart(columns.getBody());
  SmallVector<Value, 2> rc{rows.getInductionVar(), columns.getInductionVar()};
  MLIRContext *context = builder.getContext();
  SmallVector<Value, 2> index;
  for (const GatherPackDimension &d : dimensions) {
    AffineExpr expr = getAffineConstantExpr(d.base, context) +
                      getAffineDimExpr(0, context) * d.coefficient[0] +
                      getAffineDimExpr(1, context) * d.coefficient[1];
    if (d.modulus > 0)
      expr = expr + (getAffineConstantExpr(d.modBase, context) +
                     getAffineDimExpr(0, context) * d.modCoefficient[0] +
                     getAffineDimExpr(1, context) * d.modCoefficient[1])
                            .floorDiv(1) % d.modulus * d.modScale;
    Value at = affine::AffineApplyOp::create(builder, loc, AffineMap::get(2, 0, expr), rc);
    if (d.gathered) {
      Value loaded = memref::LoadOp::create(builder, loc, d.table, ValueRange{at});
      if (!loaded.getType().isIndex())
        loaded = d.zeroExtend
                     ? (Value)arith::IndexCastUIOp::create(builder, loc, builder.getIndexType(), loaded)
                     : (Value)arith::IndexCastOp::create(builder, loc, builder.getIndexType(), loaded);
      at = loaded;
    }
    index.push_back(at);
  }
  Value v = memref::LoadOp::create(builder, loc, source, index);
  affine::AffineStoreOp::create(builder, loc, v, matrix, rc);
  return matrix;
}

// --------------------------------------------------------------------------------------
// exp/general-scatter, Track B.
// --------------------------------------------------------------------------------------

namespace {
Value indexConstant(OpBuilder &builder, Location loc, int64_t value) {
  return arith::ConstantIndexOp::create(builder, loc, value);
}
/// 0 <= index < size, as an i1.
Value insideOf(OpBuilder &builder, Location loc, Value index, int64_t size) {
  Value low = arith::CmpIOp::create(builder, loc, arith::CmpIPredicate::sge, index,
                                    indexConstant(builder, loc, 0));
  Value high = arith::CmpIOp::create(builder, loc, arith::CmpIPredicate::slt, index,
                                     indexConstant(builder, loc, size));
  return arith::AndIOp::create(builder, loc, low, high);
}
} // namespace

ScatterRegions mlir::systolic::beginScatter(OpBuilder &builder, Location loc,
                                            ArrayRef<Operation *> slice, Operation *store,
                                            Value counterI, int64_t lowerI, Value counterJ,
                                            int64_t lowerJ, Value cMemref,
                                            std::array<int64_t, 2> shape, Value counterK,
                                            int64_t lowerK, int64_t depth) {
  auto cType = cast<MemRefType>(cMemref.getType());
  const int64_t sources = depth * shape[0] * shape[1];
  ScatterRegions regions;
  regions.targets = memref::AllocOp::create(
      builder, loc, MemRefType::get({sources}, builder.getIndexType()));
  // Indices found outside their memref, counted.
  Value bad = memref::AllocOp::create(builder, loc, MemRefType::get({}, builder.getIndexType()));
  memref::StoreOp::create(builder, loc, indexConstant(builder, loc, 0), bad, ValueRange{});
  {
    OpBuilder::InsertionGuard guard(builder);
    auto layers = affine::AffineForOp::create(builder, loc, 0, depth, 1);
    builder.setInsertionPointToStart(layers.getBody());
    auto rows = affine::AffineForOp::create(builder, loc, 0, shape[0], 1);
    builder.setInsertionPointToStart(rows.getBody());
    auto columns = affine::AffineForOp::create(builder, loc, 0, shape[1], 1);
    builder.setInsertionPointToStart(columns.getBody());
    Value q = layers.getInductionVar(), r = rows.getInductionVar(), c = columns.getInductionVar();
    MLIRContext *context = builder.getContext();
    auto shifted = [&](Value iv, int64_t by) -> Value {
      return affine::AffineApplyOp::create(
          builder, loc, AffineMap::get(1, 0, getAffineDimExpr(0, context) + by), ValueRange{iv});
    };
    IRMapping mapping;
    mapping.map(counterI, shifted(r, lowerI));
    mapping.map(counterJ, shifted(c, lowerJ));
    if (counterK)
      mapping.map(counterK, shifted(q, lowerK));
    Value ok = arith::ConstantIntOp::create(builder, loc, 1, 1);
    // The indices of an access as values of the re-emitted computation.
    auto indicesOf = [&](Operation *op, SmallVector<Value> &result) {
      result.clear();
      AffineMap map;
      SmallVector<Value> operands;
      if (auto load = dyn_cast<affine::AffineLoadOp>(op)) {
        map = load.getAffineMap();
        operands.assign(load.getMapOperands().begin(), load.getMapOperands().end());
      } else if (auto st = dyn_cast<affine::AffineStoreOp>(op)) {
        map = st.getAffineMap();
        operands.assign(st.getMapOperands().begin(), st.getMapOperands().end());
      } else if (auto load = dyn_cast<memref::LoadOp>(op)) {
        for (Value v : load.getIndices())
          result.push_back(mapping.lookupOrDefault(v));
        return;
      } else {
        for (Value v : cast<memref::StoreOp>(op).getIndices())
          result.push_back(mapping.lookupOrDefault(v));
        return;
      }
      SmallVector<Value> mapped;
      for (Value v : operands)
        mapped.push_back(mapping.lookupOrDefault(v));
      for (unsigned e = 0; e < map.getNumResults(); ++e)
        result.push_back(affine::AffineApplyOp::create(builder, loc, map.getSubMap({e}), mapped));
    };
    // Each index inside its memref, or 0 in its place and `ok` false.
    auto checked = [&](SmallVector<Value> &indices, MemRefType type) {
      Value zero = indexConstant(builder, loc, 0);
      for (unsigned d = 0; d < indices.size(); ++d) {
        Value in = insideOf(builder, loc, indices[d], type.getDimSize(d));
        ok = arith::AndIOp::create(builder, loc, ok, in);
        indices[d] = arith::SelectOp::create(builder, loc, in, indices[d], zero);
      }
    };
    SmallVector<Value> indices;
    for (Operation *op : slice) {
      if (isa<memref::LoadOp, affine::AffineLoadOp>(op)) {
        Value table = isa<memref::LoadOp>(op) ? cast<memref::LoadOp>(op).getMemRef()
                                              : cast<affine::AffineLoadOp>(op).getMemRef();
        indicesOf(op, indices);
        checked(indices, cast<MemRefType>(table.getType()));
        Value loaded = memref::LoadOp::create(builder, loc, table, indices);
        mapping.map(op->getResult(0), loaded);
        continue;
      }
      builder.clone(*op, mapping);
    }
    indicesOf(store, indices);
    checked(indices, cType);
    // The cell of C, row-major over its static shape.
    Value flat = indexConstant(builder, loc, 0);
    for (unsigned d = 0; d < indices.size(); ++d) {
      flat = arith::MulIOp::create(builder, loc, flat, indexConstant(builder, loc, cType.getDimSize(d)));
      flat = arith::AddIOp::create(builder, loc, flat, indices[d]);
    }
    Value source = affine::AffineApplyOp::create(
        builder, loc,
        AffineMap::get(3, 0,
                       (getAffineDimExpr(0, context) * shape[0] + getAffineDimExpr(1, context)) * shape[1] +
                           getAffineDimExpr(2, context)),
        ValueRange{q, r, c});
    memref::StoreOp::create(builder, loc, flat, regions.targets, ValueRange{source});
    Value count = memref::LoadOp::create(builder, loc, bad, ValueRange{});
    Value more = arith::AddIOp::create(builder, loc, count, indexConstant(builder, loc, 1));
    memref::StoreOp::create(builder, loc, arith::SelectOp::create(builder, loc, ok, count, more), bad,
                            ValueRange{});
  }
  Value count = memref::LoadOp::create(builder, loc, bad, ValueRange{});
  Value none = arith::CmpIOp::create(builder, loc, arith::CmpIPredicate::eq, count,
                                     indexConstant(builder, loc, 0));
  auto branch = scf::IfOp::create(builder, loc, none, /*withElseRegion=*/true);
  regions.elseBlock = &branch.getElseRegion().front();
  regions.afterThen = branch.getThenRegion().front().getTerminator();

  builder.setInsertionPoint(regions.afterThen);
  return regions;
}

Value mlir::systolic::materializeZeroMatrix(OpBuilder &builder, Location loc,
                                            std::array<int64_t, 2> shape, Type elementType) {
  Value matrix = memref::AllocOp::create(builder, loc, MemRefType::get(shape, elementType));
  Value zero = arith::ConstantOp::create(builder, loc, builder.getZeroAttr(elementType));
  auto rows = affine::AffineForOp::create(builder, loc, 0, shape[0], 1);
  OpBuilder::InsertionGuard guard(builder);
  builder.setInsertionPointToStart(rows.getBody());
  auto columns = affine::AffineForOp::create(builder, loc, 0, shape[1], 1);
  builder.setInsertionPointToStart(columns.getBody());
  affine::AffineStoreOp::create(builder, loc, zero, matrix,
                                ValueRange{rows.getInductionVar(), columns.getInductionVar()});
  return matrix;
}

void mlir::systolic::scatterAddByInverseMap(OpBuilder &builder, Location loc, Value matrix,
                                            Value targets, Value cMemref) {
  auto cType = cast<MemRefType>(cMemref.getType());
  auto mType = cast<MemRefType>(matrix.getType());
  const int64_t cells = cType.getNumElements(), sources = mType.getNumElements();
  Type index = builder.getIndexType();
  auto flatOf = [&](Value memref, int64_t n, Type element) -> Value {
    return memref::ReinterpretCastOp::create(builder, loc, MemRefType::get({n}, element), memref,
                                             builder.getIndexAttr(0),
                                             ArrayRef<OpFoldResult>{builder.getIndexAttr(n)},
                                             ArrayRef<OpFoldResult>{builder.getIndexAttr(1)});
  };
  // No dealloc: --systolic-runtime-to-llvm's buffer deallocation frees every buffer here, as
  // it frees the tables' matrices.
  Value cFlat = flatOf(cMemref, cells, cType.getElementType());
  Value mFlat = flatOf(matrix, sources, mType.getElementType());
  Value zero = indexConstant(builder, loc, 0), one = indexConstant(builder, loc, 1);
  // Layer one: bucket_offsets[0 .. cells], the first source of each cell of C.
  Value offsets = memref::AllocOp::create(builder, loc, MemRefType::get({cells + 1}, index));
  Value cursor = memref::AllocOp::create(builder, loc, MemRefType::get({cells}, index));
  Value sorted = memref::AllocOp::create(builder, loc, MemRefType::get({sources}, index));
  auto loop = [&](int64_t lo, int64_t hi, function_ref<void(Value)> body) {
    auto f = affine::AffineForOp::create(builder, loc, lo, hi, 1);
    OpBuilder::InsertionGuard guard(builder);
    builder.setInsertionPointToStart(f.getBody());
    body(f.getInductionVar());
  };
  loop(0, cells + 1, [&](Value m) { memref::StoreOp::create(builder, loc, zero, offsets, ValueRange{m}); });
  loop(0, sources, [&](Value s) {
    Value t = memref::LoadOp::create(builder, loc, targets, ValueRange{s});
    Value next = arith::AddIOp::create(builder, loc, t, one);
    Value n = memref::LoadOp::create(builder, loc, offsets, ValueRange{next});
    memref::StoreOp::create(builder, loc, arith::AddIOp::create(builder, loc, n, one), offsets,
                            ValueRange{next});
  });
  loop(1, cells + 1, [&](Value m) {
    Value previous = arith::SubIOp::create(builder, loc, m, one);
    Value a = memref::LoadOp::create(builder, loc, offsets, ValueRange{previous});
    Value b = memref::LoadOp::create(builder, loc, offsets, ValueRange{m});
    memref::StoreOp::create(builder, loc, arith::AddIOp::create(builder, loc, a, b), offsets, ValueRange{m});
  });
  // Layer two: sorted_src_idx[0 .. sources), the sources by cell, each cell's in source order.
  loop(0, cells, [&](Value m) {
    Value o = memref::LoadOp::create(builder, loc, offsets, ValueRange{m});
    memref::StoreOp::create(builder, loc, o, cursor, ValueRange{m});
  });
  loop(0, sources, [&](Value s) {
    Value t = memref::LoadOp::create(builder, loc, targets, ValueRange{s});
    Value at = memref::LoadOp::create(builder, loc, cursor, ValueRange{t});
    memref::StoreOp::create(builder, loc, s, sorted, ValueRange{at});
    memref::StoreOp::create(builder, loc, arith::AddIOp::create(builder, loc, at, one), cursor, ValueRange{t});
  });
  // Each cell of C with a source: its value plus its sources' cells of the matrix, in order,
  // written once.
  loop(0, cells, [&](Value m) {
    Value lo = memref::LoadOp::create(builder, loc, offsets, ValueRange{m});
    Value mNext = arith::AddIOp::create(builder, loc, m, one);
    Value hi = memref::LoadOp::create(builder, loc, offsets, ValueRange{mNext});
    Value any = arith::CmpIOp::create(builder, loc, arith::CmpIPredicate::ult, lo, hi);
    auto branch = scf::IfOp::create(builder, loc, any, /*withElseRegion=*/false);
    OpBuilder::InsertionGuard guard(builder);
    builder.setInsertionPoint(branch.getThenRegion().front().getTerminator());
    Value start = memref::LoadOp::create(builder, loc, cFlat, ValueRange{m});
    auto sum = scf::ForOp::create(builder, loc, lo, hi, one, ValueRange{start});
    {
      OpBuilder::InsertionGuard inner(builder);
      builder.setInsertionPointToStart(sum.getBody());
      Value s = memref::LoadOp::create(builder, loc, sorted, ValueRange{sum.getInductionVar()});
      Value v = memref::LoadOp::create(builder, loc, mFlat, ValueRange{s});
      Value acc = arith::AddFOp::create(builder, loc, sum.getRegionIterArgs()[0], v);
      scf::YieldOp::create(builder, loc, acc);
    }
    memref::StoreOp::create(builder, loc, sum.getResult(0), cFlat, ValueRange{m});
  });
}

Value mlir::systolic::materializeProductMatrices(OpBuilder &builder, Location loc, Value aTensor,
                                                 Value bTensor, int64_t M, int64_t N, int64_t K,
                                                 const std::optional<SystolicTilePlan> &plan,
                                                 const SystolicFleet &fleet,
                                                 int64_t &nextGemmIndex, Type elementType) {
  auto productsType = MemRefType::get({K, M, N}, elementType);
  Value products = memref::AllocOp::create(builder, loc, productsType);
  Value zero = arith::ConstantOp::create(builder, loc, builder.getZeroAttr(elementType));
  {
    OpBuilder::InsertionGuard guard(builder);
    SmallVector<Value, 3> ivs;
    for (int64_t extent : {K, M, N}) {
      auto f = affine::AffineForOp::create(builder, loc, 0, extent, 1);
      builder.setInsertionPointToStart(f.getBody());
      ivs.push_back(f.getInductionVar());
    }
    affine::AffineStoreOp::create(builder, loc, zero, products, ivs);
  }
  auto sizes1 = [&](ArrayRef<int64_t> v) {
    SmallVector<OpFoldResult> out;
    for (int64_t x : v)
      out.push_back(builder.getIndexAttr(x));
    return out;
  };
  for (int64_t k = 0; k < K; ++k) {
    Value aColumn = tensor::ExtractSliceOp::create(builder, loc, aTensor, sizes1({0, k}), sizes1({M, 1}),
                                                   sizes1({1, 1}));
    Value bRow = tensor::ExtractSliceOp::create(builder, loc, bTensor, sizes1({k, 0}), sizes1({1, N}),
                                                sizes1({1, 1}));
    // products[k], an M x N view.
    auto layer = memref::SubViewOp::create(
        builder, loc,
        cast<MemRefType>(memref::SubViewOp::inferRankReducedResultType({M, N}, productsType, sizes1({k, 0, 0}),
                                                                       sizes1({1, M, N}), sizes1({1, 1, 1}))),
        products, sizes1({k, 0, 0}), sizes1({1, M, N}), sizes1({1, 1, 1}));
    auto tensorType = RankedTensorType::get({M, N}, elementType);
    Value cTensor = bufferization::ToTensorOp::create(builder, loc, tensorType, layer,
                                                      /*restrict=*/true, /*writable=*/true);
    Value result = emitMatmulTiles(builder, loc, aColumn, bRow, cTensor, M, N, 1, plan, fleet, nextGemmIndex);
    writeBackMatmulResult(builder, loc, result, layer);
  }
  return products;
}

// --------------------------------------------------------------------------------------
// A GEMM whose extents are values of the run.
// --------------------------------------------------------------------------------------

namespace {
/// A[i][k], B[k][j], C[i][j]: the axis (0 I, 1 J, 2 K) of each operand's rows and columns.
constexpr unsigned kAxisOfView[3][2] = {{0, 2}, {2, 1}, {0, 1}};

/// The run-time test of a GEMM whose extents are values of the run, a conjunct at a time, in
/// this order: every extent of the run at least 1, every conjunct of the record's guard, and
/// the six extents the three views need. No range bounds an extent from above. Both
/// strategies (emitDynamicExtentTiles, emitDynamicExtentJitCall) test with it.
struct DynamicExtentTest {
  OpBuilder &builder;
  Location loc;
  Value ok;
  size_t conjuncts = 0;

  Value valueOf(const RunValue &v) {
    if (v.value)
      return v.value;
    auto type = cast<MemRefType>(v.memref.getType());
    if (!type.isDynamicDim(v.dimension))
      return indexConstant(builder, loc, type.getDimSize(v.dimension));
    return memref::DimOp::create(builder, loc, v.memref, indexConstant(builder, loc, v.dimension));
  }
  Value compare(arith::CmpIPredicate predicate, Value left, Value right) {
    return arith::CmpIOp::create(builder, loc, predicate, left, right);
  }
  void conjoin(Value condition) {
    ok = ok ? Value(arith::AndIOp::create(builder, loc, ok, condition)) : condition;
    ++conjuncts;
  }
  /// Every extent of the run at least 1, and every conjunct of the record's guard.
  void conjoinRecord(const DynamicExtentTiles &g) {
    for (unsigned a = 0; a < 3; ++a)
      if (g.upper[a])
        conjoin(compare(arith::CmpIPredicate::sge, g.upper[a], indexConstant(builder, loc, 1)));
    for (const DynamicExtentTiles::Guard &guard : g.guards) {
      Value need = indexConstant(builder, loc, guard.constant);
      for (const auto &[coefficient, term] : guard.terms) {
        if (coefficient == 0)
          continue;
        Value product = valueOf(term);
        if (coefficient != 1)
          product = arith::MulIOp::create(builder, loc, product, indexConstant(builder, loc, coefficient));
        need = arith::AddIOp::create(builder, loc, need, product);
      }
      conjoin(compare(arith::CmpIPredicate::uge, valueOf(guard.extent), need));
    }
  }
  /// extent(A, 0) >= M, extent(A, 1) >= K, extent(B, 0) >= K, extent(B, 1) >= N,
  /// extent(C, 0) >= M and extent(C, 1) >= N, by this reading of the three views, where the
  /// extent or the bound is a value of the run; `upper` holds M, N and K.
  void conjoinViews(const DynamicExtentTiles &g, const std::array<Value, 3> &upper) {
    for (unsigned x = 0; x < 3; ++x)
      for (unsigned d = 0; d < 2; ++d) {
        const unsigned a = kAxisOfView[x][d];
        auto type = cast<MemRefType>(g.memref[x].getType());
        if (!type.isDynamicDim(d) && !g.upper[a])
          continue; // Both constants: compared by whoever filled `g` in.
        conjoin(compare(arith::CmpIPredicate::uge, valueOf(RunValue{Value(), g.memref[x], d}), upper[a]));
      }
  }
  /// The test: true where it has no conjunct.
  Value result() {
    if (!ok)
      ok = arith::ConstantIntOp::create(builder, loc, 1, 1);
    return ok;
  }
};
} // namespace

size_t mlir::systolic::emitDynamicExtentTiles(OpBuilder &builder, Location loc,
                                              const DynamicExtentTiles &g, int64_t tile,
                                              const std::optional<SystolicTilePlan> &plan,
                                              const SystolicFleet &fleet, int64_t &nextGemmIndex) {
  Operation *anchor = g.anchor;
  MLIRContext *context = builder.getContext();
  builder.setInsertionPoint(anchor);
  // ok: every extent of the run at least 1, the record's guard, and the six extents the three
  // views need. No range bounds an extent from above.
  DynamicExtentTest test{builder, loc};
  test.conjoinRecord(g);
  std::array<Value, 3> upper, full;
  Value zero = indexConstant(builder, loc, 0), step = indexConstant(builder, loc, tile);
  for (unsigned a = 0; a < 3; ++a) {
    if (!g.upper[a]) {
      upper[a] = indexConstant(builder, loc, g.constantUpper[a]);
      full[a] = indexConstant(builder, loc, g.constantUpper[a] - g.constantUpper[a] % tile);
      continue;
    }
    upper[a] = g.upper[a];
    full[a] = arith::SubIOp::create(builder, loc, upper[a], arith::RemSIOp::create(builder, loc, upper[a], step));
  }
  // A[i][k], B[k][j], C[i][j]: the axis of each operand's rows and columns.
  const auto &axisOf = kAxisOfView;
  test.conjoinViews(g, upper);
  Value ok = test.result();
  const size_t conjuncts = test.conjuncts;

  auto branch = scf::IfOp::create(builder, loc, ok, /*withElseRegion=*/true);
  builder.setInsertionPoint(branch.getThenRegion().front().getTerminator());
  // The tiles.
  {
    OpBuilder::InsertionGuard guard(builder);
    std::array<Value, 3> at;
    for (unsigned a = 0; a < 3; ++a) {
      auto loop = scf::ForOp::create(builder, loc, zero, full[a], step);
      builder.setInsertionPoint(loop.getBody()->getTerminator());
      at[a] = loop.getInductionVar();
    }
    Type elementType = cast<MemRefType>(g.memref[2].getType()).getElementType();
    auto tensorType = RankedTensorType::get({tile, tile}, elementType);
    std::array<Value, 3> view, tensor;
    for (unsigned x = 0; x < 3; ++x) {
      SmallVector<OpFoldResult, 2> offsets{at[axisOf[x][0]], at[axisOf[x][1]]};
      SmallVector<OpFoldResult, 2> sizes{builder.getIndexAttr(tile), builder.getIndexAttr(tile)};
      SmallVector<OpFoldResult, 2> strides{builder.getIndexAttr(1), builder.getIndexAttr(1)};
      view[x] = memref::SubViewOp::create(builder, loc, g.memref[x], offsets, sizes, strides);
      tensor[x] = bufferization::ToTensorOp::create(builder, loc, tensorType, view[x], /*restrict=*/true,
                                                    /*writable=*/x == 2);
    }
    Value result =
        emitMatmulTiles(builder, loc, tensor[0], tensor[1], tensor[2], tile, tile, tile, plan, fleet, nextGemmIndex);
    writeBackMatmulResult(builder, loc, result, view[2]);
  }
  // The nest again, over what the tiles leave.
  auto again = [&](std::array<Value, 3> lower, std::array<Value, 3> higher) {
    Operation *copy = builder.clone(*anchor);
    std::array<Operation *, 3> loops{copy, nullptr, nullptr};
    for (unsigned d = 1; d < 3; ++d)
      for (Operation &op : loops[d - 1]->getRegion(0).front())
        if (isa<scf::ForOp, affine::AffineForOp>(op))
          loops[d] = &op;
    AffineMap symbol = AffineMap::get(0, 1, getAffineSymbolExpr(0, context));
    for (unsigned a = 0; a < 3; ++a) {
      Operation *loop = loops[g.depth[a]];
      if (auto f = dyn_cast<scf::ForOp>(loop)) {
        f.setLowerBound(lower[a]);
        f.setUpperBound(higher[a]);
      } else {
        auto affineLoop = cast<affine::AffineForOp>(loop);
        affineLoop.setLowerBound(ValueRange{lower[a]}, symbol);
        affineLoop.setUpperBound(ValueRange{higher[a]}, symbol);
      }
    }
  };
  again({zero, zero, full[2]}, {full[0], full[1], upper[2]});
  again({zero, full[1], zero}, {full[0], upper[1], upper[2]});
  again({full[0], zero, zero}, {upper[0], upper[1], upper[2]});
  // Elsewhere: the nest as written.
  anchor->moveBefore(branch.getElseRegion().front().getTerminator());
  return conjuncts;
}

FunctionType mlir::systolic::dynamicExtentJitCalleeType(MLIRContext *context) {
  Type index = IndexType::get(context), i8 = IntegerType::get(context, 8), i32 = IntegerType::get(context, 32);
  auto view = MemRefType::get({ShapedType::kDynamic, ShapedType::kDynamic}, Float32Type::get(context));
  auto bytes = MemRefType::get({ShapedType::kDynamic}, i8);
  return FunctionType::get(context, {view, view, view, index, index, index, bytes}, {i32});
}

size_t mlir::systolic::emitDynamicExtentJitCall(OpBuilder &builder, Location loc,
                                                const DynamicExtentTiles &g, StringRef callee,
                                                StringRef templateText) {
  Operation *anchor = g.anchor;
  MLIRContext *context = builder.getContext();
  auto module = anchor->getParentOfType<ModuleOp>();
  Type i1 = builder.getI1Type(), i8 = builder.getI8Type(), i32 = builder.getI32Type();
  auto viewType = MemRefType::get({ShapedType::kDynamic, ShapedType::kDynamic}, Float32Type::get(context));
  auto bytesType = MemRefType::get({int64_t(templateText.size())}, i8);
  auto anyBytesType = MemRefType::get({ShapedType::kDynamic}, i8);

  // At the top of the module: the template's bytes, and the callee, declared once.
  std::string symbol;
  {
    OpBuilder::InsertionGuard guard(builder);
    builder.setInsertionPointToStart(module.getBody());
    for (unsigned n = 0;; ++n) {
      symbol = (llvm::Twine("__systolic_jit_template_") + llvm::Twine(n)).str();
      if (!SymbolTable::lookupSymbolIn(module, symbol))
        break;
    }
    ArrayRef<int8_t> bytes(reinterpret_cast<const int8_t *>(templateText.data()), templateText.size());
    auto initial = DenseElementsAttr::get(RankedTensorType::get(bytesType.getShape(), i8), bytes);
    memref::GlobalOp::create(builder, loc, symbol, builder.getStringAttr("private"), bytesType, initial,
                             /*constant=*/true, /*alignment=*/IntegerAttr());
    if (!SymbolTable::lookupSymbolIn(module, callee)) {
      auto declaration = func::FuncOp::create(builder, loc, callee, dynamicExtentJitCalleeType(context));
      declaration.setPrivate();
      declaration->setAttr(LLVM::LLVMDialect::getEmitCWrapperAttrName(), UnitAttr::get(context));
    }
  }

  // The test, the same conjuncts in the same order as emitDynamicExtentTiles'.
  builder.setInsertionPoint(anchor);
  DynamicExtentTest test{builder, loc};
  test.conjoinRecord(g);
  std::array<Value, 3> upper;
  for (unsigned a = 0; a < 3; ++a)
    upper[a] = g.upper[a] ? g.upper[a] : indexConstant(builder, loc, g.constantUpper[a]);
  test.conjoinViews(g, upper);
  Value ok = test.result();

  // ran = ok ? callee(A, B, C, M, N, K, template) == 0 : false
  auto attempt = scf::IfOp::create(builder, loc, TypeRange{i1}, ok, /*withElseRegion=*/true);
  {
    OpBuilder::InsertionGuard guard(builder);
    builder.setInsertionPointToStart(&attempt.getThenRegion().front());
    SmallVector<Value, 7> operands;
    for (unsigned x = 0; x < 3; ++x) {
      Value view = g.memref[x];
      if (view.getType() != viewType)
        view = memref::CastOp::create(builder, loc, viewType, view);
      operands.push_back(view);
    }
    operands.append(upper.begin(), upper.end());
    Value bytes = memref::GetGlobalOp::create(builder, loc, bytesType, symbol);
    operands.push_back(memref::CastOp::create(builder, loc, anyBytesType, bytes));
    auto call = func::CallOp::create(builder, loc, callee, TypeRange{i32}, operands);
    Value ran = arith::CmpIOp::create(builder, loc, arith::CmpIPredicate::eq, call.getResult(0),
                                      arith::ConstantIntOp::create(builder, loc, 0, 32));
    scf::YieldOp::create(builder, loc, ran);
    builder.setInsertionPointToStart(&attempt.getElseRegion().front());
    scf::YieldOp::create(builder, loc, ValueRange{arith::ConstantIntOp::create(builder, loc, 0, 1)});
  }
  // if !ran: the nest as written.
  Value notRan =
      arith::XOrIOp::create(builder, loc, attempt.getResult(0), arith::ConstantIntOp::create(builder, loc, 1, 1));
  auto fallback = scf::IfOp::create(builder, loc, notRan, /*withElseRegion=*/false);
  anchor->moveBefore(fallback.getThenRegion().front().getTerminator());
  return test.conjuncts;
}
