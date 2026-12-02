//===- FrontendHandoff.cpp - What the front end handed off -----------------===//
//
// See Systolic/FrontendHandoff.h. The file is read line by line, and only the lines that
// carry a verdict are understood; the rest of the report (extents, levels, the command) is
// for its reader and is skipped.
//
//===----------------------------------------------------------------------===//

#include "Systolic/FrontendHandoff.h"

#include "llvm/ADT/StringExtras.h"
#include "llvm/Support/MemoryBuffer.h"

using namespace mlir;
using namespace mlir::systolic;

namespace {

/// `nest <N> of <F>` at the start of `line`: the two, and what follows them.
bool takeNest(StringRef &line, unsigned &ordinal, StringRef &function) {
  StringRef rest = line;
  if (!rest.consume_front("nest "))
    return false;
  size_t digits = rest.find_first_not_of("0123456789");
  if (digits == 0 || digits == StringRef::npos || rest.substr(0, digits).getAsInteger(10, ordinal))
    return false;
  rest = rest.substr(digits);
  if (!rest.consume_front(" of "))
    return false;
  size_t name = rest.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.$-");
  if (name == 0)
    return false;
  function = rest.substr(0, name);
  line = name == StringRef::npos ? StringRef() : rest.substr(name);
  return true;
}

bool isSha256(StringRef text) {
  return text.size() == 64 &&
         llvm::all_of(text, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

} // namespace

FailureOr<FrontendHandoff> FrontendHandoff::load(StringRef path, std::string &error) {
  auto refuse = [&](const llvm::Twine &why) {
    error = (path + ": " + why).str();
    return failure();
  };
  llvm::ErrorOr<std::unique_ptr<llvm::MemoryBuffer>> buffer = llvm::MemoryBuffer::getFile(path);
  if (!buffer)
    return refuse("cannot be read: " + buffer.getError().message());
  SmallVector<StringRef> lines;
  (*buffer)->getBuffer().split(lines, '\n', -1, /*KeepEmpty=*/false);
  if (lines.empty())
    return refuse("the file is empty, and a hand-off begins with the line of gemm-opt's systolic target");

  FrontendHandoff handoff;
  // The first line: whose report this is, and the index width of its contracts.
  {
    StringRef head = lines.front();
    size_t at = head.rfind(" at a ");
    StringRef tail = at == StringRef::npos ? StringRef() : head.substr(at + 6);
    if (!head.consume_front("// gemm-opt: target systolic on ") || !tail.consume_back("-bit index") ||
        tail.getAsInteger(10, handoff.width) || handoff.width == 0)
      return refuse("no hand-off of gemm-opt's systolic target: its first line is \"" + lines.front() +
                    "\", and such a file begins \"// gemm-opt: target systolic on <records> at a <W>-bit "
                    "index\"");
  }
  // The last line: how many nests the report accepts. A file cut short has none.
  unsigned said = 0;
  {
    StringRef tail = lines.back();
    size_t comma = tail.find(" accepted, ");
    if (!tail.consume_front("// ") || comma == StringRef::npos || !tail.ends_with(" refused") ||
        tail.substr(0, comma - 3).getAsInteger(10, said))
      return refuse("the hand-off is cut short: its last line is \"" + lines.back() +
                    "\", and such a file ends \"// <A> accepted, <R> refused\"");
  }

  for (size_t i = 1; i + 1 < lines.size(); ++i) {
    StringRef line = lines[i];
    unsigned ordinal = 0;
    StringRef function;
    if (!takeNest(line, ordinal, function))
      continue;
    Verdict &verdict = handoff.verdicts[function][ordinal];
    if (line == ": target systolic: accepted") {
      // The line after it names the binding the contract was made for.
      StringRef next = i + 2 < lines.size() ? lines[i + 1] : StringRef();
      unsigned again = 0;
      StringRef same;
      if (!next.consume_front("handoff: ") || !takeNest(next, again, same) || again != ordinal ||
          same != function || !next.consume_front(", binding sha256 ") || !isSha256(next))
        return refuse("line " + llvm::Twine(i + 1) + " accepts nest " + llvm::Twine(ordinal) + " of " + function +
                      ", and the line after it does not name that nest's binding (\"handoff: nest <N> of <F>, "
                      "binding sha256 <64 hex digits>\")");
      if (verdict.accepted || !verdict.refusal.empty())
        return refuse("nest " + llvm::Twine(ordinal) + " of " + function + " has two verdicts");
      verdict.accepted = true;
      verdict.binding = next.str();
      ++handoff.acceptedCount;
      continue;
    }
    StringRef reason = line;
    if (reason.consume_front(": target systolic: refused: ") || reason.consume_front(": no contract: ")) {
      if (verdict.accepted)
        return refuse("nest " + llvm::Twine(ordinal) + " of " + function + " has two verdicts");
      if (!verdict.refusal.empty())
        verdict.refusal += "; ";
      verdict.refusal += reason.str();
      continue;
    }
    // A line that names a nest and says anything else is a verdict this reader does not
    // know: of another target, or of another version of the report.
    return refuse("line " + llvm::Twine(i + 1) + " is no verdict of the systolic target: \"" + lines[i] + "\"");
  }
  if (said != handoff.acceptedCount)
    return refuse("the hand-off says that " + llvm::Twine(said) + " nest(s) are accepted, and " +
                  llvm::Twine(handoff.acceptedCount) + " are in it");
  return handoff;
}

bool FrontendHandoff::accepts(StringRef function, unsigned ordinal, StringRef bindingSha256, unsigned indexWidth,
                              std::string &why) const {
  static const char *const who = "the front end (gemm-opt --target=systolic) did not hand the nest off: ";
  auto ofFunction = verdicts.find(function);
  const Verdict *verdict = nullptr;
  if (ofFunction != verdicts.end()) {
    auto ofNest = ofFunction->second.find(ordinal);
    if (ofNest != ofFunction->second.end())
      verdict = &ofNest->second;
  }
  if (!verdict) {
    why = std::string(who) + "the hand-off has no verdict for it";
    return false;
  }
  if (!verdict->accepted) {
    why = who + verdict->refusal;
    return false;
  }
  if (width != indexWidth) {
    why = (llvm::Twine(who) + "its contracts are made at a " + llvm::Twine(width) +
           "-bit index, and this module's index is " + llvm::Twine(indexWidth) + " bits wide")
              .str();
    return false;
  }
  if (verdict->binding != bindingSha256) {
    why = std::string(who) + "the nest it accepts is another version of this one (the binding of its contract "
                             "is not this nest's)";
    return false;
  }
  return true;
}
