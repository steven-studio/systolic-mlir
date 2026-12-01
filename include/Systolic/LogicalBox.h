//===- LogicalBox.h - A box of the logical GEMM space ------------*- C++ -*-===//
//
// The coordinates I, J and K of a GEMM and a rectangular region of them. A plain value: the
// partitioner of a recognized GEMM (Systolic/AffineMatmulPartitioning.h) produces boxes, and
// the steps every lowering shares (Systolic/MatmulTileLowering.h) take the plan's tiles as
// boxes. It is a header of its own so that the second does not need the first, which
// brings the affine recognizer with it.
//
//===----------------------------------------------------------------------===//

#ifndef SYSTOLIC_LOGICALBOX_H
#define SYSTOLIC_LOGICALBOX_H

#include <array>
#include <cstdint>

namespace mlir {
namespace systolic {

/// Logical GEMM coordinates, in the order LogicalBox and DenseLogicalGemm
/// index them.
enum LogicalGemmDim : unsigned { kLogicalI = 0, kLogicalJ = 1, kLogicalK = 2 };

/// A rectangular region of the dense logical GEMM space: the ordinals
/// lower[d] .. lower[d] + extent[d] - 1 of logical coordinate d (I, J, K).
struct LogicalBox {
  std::array<int64_t, 3> lower{};
  std::array<int64_t, 3> extent{};

  int64_t volume() const { return extent[0] * extent[1] * extent[2]; }
};

} // namespace systolic
} // namespace mlir

#endif // SYSTOLIC_LOGICALBOX_H
