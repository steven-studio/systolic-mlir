//===- FrontendHandoff.h - What the front end handed off --------*- C++ -*-===//
//
// The hand-off of a module's loop nests by the front end, as `gemm-opt --target=systolic`
// writes it (gemm-opt-mlir, GemmOpt/Backend): the verdict of its systolic target on the
// contract of each nest, made of the nest's record. The lowering from records reads it with
// handoff=FILE and leaves every nest that is not accepted in it.
//
// It is one of two layers, and each can only refuse. The front end refuses a contract its
// target does not take; the lowering then checks the record of what is left against the nest
// in front of it (Systolic/NestRecordChecks.h, Systolic/NestRecordLowering.h), the alias
// gate and the floating-point policy. Nothing read here makes the lowering accept a nest it
// would refuse without the file: accepts() is asked first, and what it lets through is
// checked as if no hand-off had been given.
//
// The file is a report written for a reader, and it is read strictly, for the lines that
// carry a verdict and for nothing else:
//
//   // gemm-opt: target systolic on <records> at a <W>-bit index        the first line
//   nest <N> of <F>: target systolic: accepted
//   handoff: nest <N> of <F>, binding sha256 <64 hex digits>           the line after it
//   nest <N> of <F>: target systolic: refused: <reason>                 one a reason
//   nest <N> of <F>: no contract: <reason>
//   // <A> accepted, <R> refused                                        the last line
//
// A file whose first line is not the systolic target's, whose last line is missing (a file
// cut short), whose count of accepted nests is not the number read, or in which an accepted
// nest has no binding, is no hand-off, and the pass fails. A nest the file has no verdict
// for is not accepted.
//
// An accepted nest is the nest in front of the lowering only when its binding is: the
// SHA-256 of the binding (Systolic/NestBinding.h) the contract was made for is compared with
// the one computed now, so a hand-off of another version of the function accepts nothing
// here. The index width the contracts were made at is compared too.
//
//===----------------------------------------------------------------------===//

#ifndef SYSTOLIC_FRONTENDHANDOFF_H
#define SYSTOLIC_FRONTENDHANDOFF_H

#include "mlir/Support/LLVM.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/StringMap.h"

#include <string>

namespace mlir {
namespace systolic {

class FrontendHandoff {
public:
  /// Reads `path`. Failure, with the reason in `error`, when it is no hand-off of the
  /// systolic target (see above).
  static FailureOr<FrontendHandoff> load(StringRef path, std::string &error);

  /// Whether the front end handed off nest `ordinal` of `function`, as the nest whose
  /// binding has the SHA-256 `bindingSha256`, at the index width `indexWidth`. When not,
  /// `why` says so, with the front end's own reason where it gave one.
  bool accepts(StringRef function, unsigned ordinal, StringRef bindingSha256, unsigned indexWidth,
               std::string &why) const;

  /// The number of nests the file accepts.
  unsigned accepted() const { return acceptedCount; }

private:
  struct Verdict {
    bool accepted = false;
    std::string binding; // Of an accepted nest: the SHA-256 its contract was made for.
    std::string refusal; // Of a nest that is not: the front end's reasons, joined.
  };
  llvm::StringMap<llvm::DenseMap<unsigned, Verdict>> verdicts;
  unsigned width = 0;
  unsigned acceptedCount = 0;
};

} // namespace systolic
} // namespace mlir

#endif // SYSTOLIC_FRONTENDHANDOFF_H
