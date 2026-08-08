#include "regexp.h"

#include <cctype>
#include <cstdlib>
#include <limits>

namespace {

constexpr size_t kNone = std::numeric_limits<size_t>::max();

// A counted repeat is compiled by copying its body, so both the count and the
// resulting program need a ceiling.
constexpr size_t kMaxRepeat = 1000;
constexpr size_t kMaxProgram = 20000;

bool is_digit(unsigned char c) { return c >= '0' && c <= '9'; }
bool is_word(unsigned char c) {
  return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         c == '_';
}
bool is_space(unsigned char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
         c == '\v';
}

int hex_value(unsigned char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

} // namespace

// A recursive-descent parser that emits straight into the instruction vector.
//
// Quantifiers need to wrap code that has already been emitted, which they do
// by lifting it back out of the program and re-appending it with every
// internal jump shifted. That is the price of one-pass emission, and it keeps
// the alternative -- a separate AST -- out of the file.
struct RegexpCompiler {
  using Op = Regexp::Op;
  using Inst = Regexp::Inst;
  using ByteClass = Regexp::ByteClass;

  const std::string &pattern;
  Regexp &out;
  size_t pos = 0;

  RegexpCompiler(const std::string &pattern, Regexp &out)
      : pattern(pattern), out(out) {}

  bool fail(const std::string &message) {
    if (out.error_.empty()) {
      out.error_ = message;
    }
    return false;
  }

  bool done() const { return pos >= pattern.size(); }
  char peek() const { return done() ? '\0' : pattern[pos]; }
  size_t here() const { return out.program_.size(); }

  size_t emit(Inst inst) {
    if (out.program_.size() >= kMaxProgram) {
      fail("pattern is too large");
      return 0;
    }
    out.program_.push_back(inst);
    return out.program_.size() - 1;
  }

  // Case folding happens at compile time, so the matcher stays a plain byte
  // test: an insensitive letter becomes a two-element class.
  void emitByte(unsigned char value) {
    if (out.ignore_case_ && std::isalpha(value)) {
      ByteClass set(256, false);
      set[static_cast<unsigned char>(std::tolower(value))] = true;
      set[static_cast<unsigned char>(std::toupper(value))] = true;
      emitClass(std::move(set));
      return;
    }
    Inst inst;
    inst.op = Op::Byte;
    inst.arg = value;
    emit(inst);
  }

  void emitClass(ByteClass set) {
    if (out.ignore_case_) {
      for (int c = 'a'; c <= 'z'; ++c) {
        const size_t lower = static_cast<size_t>(c);
        const size_t upper = static_cast<size_t>(std::toupper(c));
        const bool either = set[lower] || set[upper];
        set[lower] = either;
        set[upper] = either;
      }
    }
    if (out.classes_.size() >= 255) {
      fail("too many character classes");
      return;
    }
    Inst inst;
    inst.op = Op::Class;
    inst.arg = static_cast<uint8_t>(out.classes_.size());
    out.classes_.push_back(std::move(set));
    emit(inst);
  }

  // ---------------------------------------------------------------- escapes

  // Adds what the class escape `\c` stands for to `set`; false if `c` is not
  // one of them.
  bool addClassEscape(char c, ByteClass &set) {
    bool (*test)(unsigned char) = nullptr;
    bool negate = false;
    switch (c) {
    case 'd': test = is_digit; break;
    case 'D': test = is_digit; negate = true; break;
    case 'w': test = is_word; break;
    case 'W': test = is_word; negate = true; break;
    case 's': test = is_space; break;
    case 'S': test = is_space; negate = true; break;
    default: return false;
    }
    for (size_t i = 0; i < 256; ++i) {
      if (test(static_cast<unsigned char>(i)) != negate) {
        set[i] = true;
      }
    }
    return true;
  }

  // Reads the escape at `pos` (sitting on the backslash) as one byte. Leaves
  // `pos` alone and returns false when it is a class escape instead.
  bool readByteEscape(unsigned char &value) {
    const size_t save = pos;
    ++pos;
    if (done()) {
      pos = save;
      return false;
    }
    const char c = pattern[pos++];
    switch (c) {
    case 'n': value = '\n'; return true;
    case 'r': value = '\r'; return true;
    case 't': value = '\t'; return true;
    case 'f': value = '\f'; return true;
    case 'v': value = '\v'; return true;
    case 'a': value = '\a'; return true;
    case 'e': value = 0x1b; return true;
    case '0': value = '\0'; return true;
    case 'x': {
      if (pos + 2 > pattern.size()) {
        pos = save;
        return false;
      }
      const int hi = hex_value(static_cast<unsigned char>(pattern[pos]));
      const int lo = hex_value(static_cast<unsigned char>(pattern[pos + 1]));
      if (hi < 0 || lo < 0) {
        pos = save;
        return false;
      }
      pos += 2;
      value = static_cast<unsigned char>(hi * 16 + lo);
      return true;
    }
    default:
      break;
    }
    // A backslash before punctuation is that character itself: `\.`, `\\`.
    if (!std::isalnum(static_cast<unsigned char>(c))) {
      value = static_cast<unsigned char>(c);
      return true;
    }
    pos = save;
    return false;
  }

  // ---------------------------------------------------------------- classes

  bool parseClass() {
    ++pos; // '['
    ByteClass set(256, false);
    const bool negated = peek() == '^';
    if (negated) {
      ++pos;
    }

    // A ']' in first position is a literal ']', as in every other dialect.
    bool first = true;
    while (!done() && (pattern[pos] != ']' || first)) {
      first = false;

      unsigned char low = 0;
      if (pattern[pos] == '\\') {
        if (pos + 1 < pattern.size() && addClassEscape(pattern[pos + 1], set)) {
          pos += 2;
          continue;
        }
        if (!readByteEscape(low)) {
          return fail("bad escape in [...]");
        }
      } else {
        low = static_cast<unsigned char>(pattern[pos++]);
      }

      // A '-' just before the ']' is a literal dash, not a range.
      if (peek() == '-' && pos + 1 < pattern.size() && pattern[pos + 1] != ']') {
        ++pos;
        unsigned char high = 0;
        if (pattern[pos] == '\\') {
          if (!readByteEscape(high)) {
            return fail("bad escape in [...]");
          }
        } else {
          high = static_cast<unsigned char>(pattern[pos++]);
        }
        if (high < low) {
          return fail("reversed range in [...]");
        }
        for (size_t i = low; i <= high; ++i) {
          set[i] = true;
        }
      } else {
        set[low] = true;
      }
    }

    if (done()) {
      return fail("unterminated [");
    }
    ++pos; // ']'

    if (negated) {
      set.flip();
    }
    emitClass(std::move(set));
    return true;
  }

  // ------------------------------------------------------------------ atoms

  bool parseAtom() {
    if (done()) {
      return fail("expected something to match");
    }

    const char c = peek();
    if (c == '(') {
      ++pos;
      // `(?:` is accepted and means the same as `(`: there are no captures
      // here, so every group is already non-capturing.
      if (pattern.compare(pos, 2, "?:") == 0) {
        pos += 2;
      }
      if (!parseAlternation()) {
        return false;
      }
      if (peek() != ')') {
        return fail("unterminated (");
      }
      ++pos;
      return true;
    }
    if (c == '[') {
      return parseClass();
    }
    if (c == '.') {
      ++pos;
      emit(Inst{Op::Any, 0, 0, 0});
      return true;
    }
    if (c == '^') {
      ++pos;
      emit(Inst{Op::FileStart, 0, 0, 0});
      return true;
    }
    if (c == '$') {
      ++pos;
      emit(Inst{Op::FileEnd, 0, 0, 0});
      return true;
    }
    if (c == '\\') {
      ByteClass set(256, false);
      if (pos + 1 < pattern.size() && addClassEscape(pattern[pos + 1], set)) {
        pos += 2;
        emitClass(std::move(set));
        return true;
      }
      unsigned char value = 0;
      if (!readByteEscape(value)) {
        return fail("bad escape");
      }
      emitByte(value);
      return true;
    }
    if (c == '*' || c == '+' || c == '?') {
      return fail(std::string("nothing for ") + c + " to repeat");
    }
    if (c == ')' || c == '|') {
      return fail("expected something to match");
    }

    ++pos;
    emitByte(static_cast<unsigned char>(c));
    return true;
  }

  // ------------------------------------------------------------ quantifiers

  // Lifts [from, end) out of the program and returns it.
  std::vector<Inst> lift(size_t from) {
    std::vector<Inst> body(out.program_.begin() + static_cast<long>(from),
                           out.program_.end());
    out.program_.resize(from);
    return body;
  }

  // Re-appends `body` (compiled at `from`) at the end, shifting its internal
  // targets by the distance moved.
  void append(const std::vector<Inst> &body, size_t from) {
    const long delta = static_cast<long>(here()) - static_cast<long>(from);
    for (Inst inst : body) {
      if (inst.op == Op::Split || inst.op == Op::Jump) {
        inst.x = static_cast<size_t>(static_cast<long>(inst.x) + delta);
        inst.y = static_cast<size_t>(static_cast<long>(inst.y) + delta);
      }
      emit(inst);
    }
  }

  // L: Split(body, out); body; Jump L; out:
  void wrapStar(size_t start, bool greedy) {
    const std::vector<Inst> body = lift(start);
    const size_t split = emit(Inst{Op::Split, 0, 0, 0});
    const size_t body_start = here();
    append(body, start);
    emit(Inst{Op::Jump, 0, split, 0});
    const size_t after = here();
    out.program_[split].x = greedy ? body_start : after;
    out.program_[split].y = greedy ? after : body_start;
  }

  // body; Split(body, out)  -- the body is already in place.
  void wrapPlus(size_t start, bool greedy) {
    const size_t split = emit(Inst{Op::Split, 0, 0, 0});
    const size_t after = here();
    out.program_[split].x = greedy ? start : after;
    out.program_[split].y = greedy ? after : start;
  }

  // `low` mandatory copies, then either `high - low` optional ones or, when
  // the count was open-ended, one more copy under a star.
  bool wrapCounted(size_t start, size_t low, size_t high, bool open,
                   bool greedy) {
    const std::vector<Inst> body = lift(start);

    for (size_t i = 0; i < low; ++i) {
      append(body, start);
      if (here() >= kMaxProgram) {
        return fail("pattern is too large");
      }
    }

    if (open) {
      // `a{2,}` is `aa` followed by `a*`, which is both correct and far
      // smaller than pretending the upper bound is some large number.
      const size_t star_start = here();
      append(body, start);
      wrapStar(star_start, greedy);
      return out.error_.empty();
    }

    std::vector<size_t> splits;
    for (size_t i = low; i < high; ++i) {
      splits.push_back(emit(Inst{Op::Split, 0, 0, 0}));
      append(body, start);
      if (here() >= kMaxProgram) {
        return fail("pattern is too large");
      }
    }

    const size_t after = here();
    for (const size_t split : splits) {
      const size_t body_start = split + 1;
      out.program_[split].x = greedy ? body_start : after;
      out.program_[split].y = greedy ? after : body_start;
    }
    return out.error_.empty();
  }

  // Reads `{m}`, `{m,}` or `{m,n}`. Returns false without consuming anything
  // when what follows is not a count, so `a{` stays a literal brace.
  bool parseCount(size_t &low, size_t &high, bool &open) {
    const size_t save = pos;
    ++pos; // '{'

    std::string first, second;
    while (!done() && is_digit(static_cast<unsigned char>(peek()))) {
      first += pattern[pos++];
    }
    if (first.empty()) {
      pos = save;
      return false;
    }

    open = false;
    if (peek() == ',') {
      ++pos;
      while (!done() && is_digit(static_cast<unsigned char>(peek()))) {
        second += pattern[pos++];
      }
      open = second.empty();
    } else {
      second = first;
    }
    if (peek() != '}') {
      pos = save;
      return false;
    }
    ++pos;

    low = static_cast<size_t>(std::strtoul(first.c_str(), nullptr, 10));
    high = open ? low : static_cast<size_t>(
                            std::strtoul(second.c_str(), nullptr, 10));
    return true;
  }

  bool parseRepeat() {
    const size_t start = here();
    if (!parseAtom()) {
      return false;
    }

    const char c = peek();
    size_t low = 0, high = 0;
    bool open = false;

    if (c == '*') {
      ++pos;
    } else if (c == '+') {
      ++pos;
    } else if (c == '?') {
      ++pos;
      low = 0;
      high = 1;
    } else if (c == '{' && parseCount(low, high, open)) {
      if (!open && high < low) {
        return fail("{m,n} with n below m");
      }
      if (low > kMaxRepeat || high > kMaxRepeat) {
        return fail("repeat count is too large");
      }
    } else {
      return true; // Not quantified.
    }

    // A trailing `?` makes the quantifier lazy.
    bool greedy = true;
    if (peek() == '?') {
      greedy = false;
      ++pos;
    }

    if (c == '*') {
      wrapStar(start, greedy);
    } else if (c == '+') {
      wrapPlus(start, greedy);
    } else {
      return wrapCounted(start, low, high, open, greedy);
    }
    return out.error_.empty();
  }

  // --------------------------------------------------------------- sequence

  bool parseConcat() {
    while (!done() && peek() != '|' && peek() != ')') {
      if (!parseRepeat()) {
        return false;
      }
    }
    return true;
  }

  // Split(left, right); left; Jump end; right; end:
  bool parseAlternation() {
    const size_t start = here();
    if (!parseConcat()) {
      return false;
    }
    if (peek() != '|') {
      return true;
    }

    const std::vector<Inst> left = lift(start);
    const size_t split = emit(Inst{Op::Split, 0, 0, 0});
    const size_t left_start = here();
    append(left, start);
    const size_t jump = emit(Inst{Op::Jump, 0, 0, 0});
    const size_t right_start = here();

    ++pos; // '|'
    if (!parseAlternation()) {
      return false;
    }

    out.program_[split].x = left_start;
    out.program_[split].y = right_start;
    out.program_[jump].x = here();
    return out.error_.empty();
  }

  bool compile() {
    if (pattern.compare(0, 4, "(?i)") == 0) {
      out.ignore_case_ = true;
      pos = 4;
    }
    if (pos >= pattern.size()) {
      return fail("empty pattern");
    }
    if (!parseAlternation()) {
      return false;
    }
    if (!done()) {
      return fail(peek() == ')' ? "unmatched )" : "trailing junk in pattern");
    }
    emit(Inst{Op::Match, 0, 0, 0});
    return out.error_.empty();
  }
};

Regexp::Regexp(const std::string &pattern) {
  RegexpCompiler compiler(pattern, *this);
  if (!compiler.compile()) {
    program_.clear();
    classes_.clear();
    if (error_.empty()) {
      error_ = "bad pattern";
    }
  }
}

// The Pike VM.
//
// Two priority-ordered thread lists, each holding a program counter and the
// offset that attempt started at. A program counter appears at most once per
// list, which is what collapses the exponential blow-up of a backtracker into
// a single linear pass -- and, incidentally, what stops `(a*)*` from looping
// forever on the empty string.
bool Regexp::run(const uint8_t *data, size_t size, size_t begin,
                 size_t anchor_at, bool at_file_start, bool at_file_end,
                 size_t &match_begin, size_t &match_end) const {
  if (!ok() || program_.empty()) {
    return false;
  }

  struct Thread {
    size_t pc;
    size_t start;
  };

  std::vector<Thread> current, next;
  // Each list remembers the input position it was built for, so membership is
  // a comparison rather than an array to clear on every byte.
  std::vector<size_t> seen_current(program_.size(), kNone);
  std::vector<size_t> seen_next(program_.size(), kNone);

  bool found = false;
  size_t best_begin = 0, best_end = 0;

  // Follows the zero-width instructions, so a list only ever holds threads
  // parked on something that consumes a byte. Iterative: a chain of splits can
  // be as long as the program, and recursion here would be a stack overflow
  // waiting for the right pattern.
  std::vector<size_t> pending;
  const auto add = [&](std::vector<Thread> &list, std::vector<size_t> &seen,
                       size_t tag, size_t pc, size_t start, size_t at) {
    pending.clear();
    pending.push_back(pc);
    while (!pending.empty()) {
      const size_t current_pc = pending.back();
      pending.pop_back();
      if (current_pc >= program_.size() || seen[current_pc] == tag) {
        continue;
      }
      seen[current_pc] = tag;

      const Inst &inst = program_[current_pc];
      switch (inst.op) {
      case Op::Jump:
        pending.push_back(inst.x);
        break;
      case Op::Split:
        // Lower priority pushed first, so the preferred branch comes off the
        // stack and is registered ahead of it.
        pending.push_back(inst.y);
        pending.push_back(inst.x);
        break;
      case Op::FileStart:
        if (at == 0 && at_file_start) {
          pending.push_back(current_pc + 1);
        }
        break;
      case Op::FileEnd:
        if (at == size && at_file_end) {
          pending.push_back(current_pc + 1);
        }
        break;
      default:
        list.push_back({current_pc, start});
        break;
      }
    }
  };

  for (size_t at = begin;; ++at) {
    // A fresh attempt may start here, at the lowest priority: any match it
    // finds begins further right than one already in progress.
    const bool may_start =
        !found && (anchor_at == kNone || at == anchor_at);
    if (may_start) {
      add(current, seen_current, at, 0, at, at);
    }

    if (current.empty()) {
      // Nothing running and nothing new can start: no later match is possible.
      if (found || anchor_at != kNone || at >= size) {
        break;
      }
    }

    const int byte = at < size ? static_cast<int>(data[at]) : -1;

    next.clear();
    for (size_t i = 0; i < current.size(); ++i) {
      const Thread thread = current[i];

      // A match longer than this is not reported. The whole-file search
      // overlaps its blocks by exactly this much, so a longer one would be
      // found or missed depending on where a block boundary happened to fall.
      // A bounded answer beats a silently unreliable one.
      if (at - thread.start > kMaxMatch) {
        continue;
      }

      const Inst &inst = program_[thread.pc];
      switch (inst.op) {
      case Op::Match:
        best_begin = thread.start;
        best_end = at;
        found = true;
        // Everything after this in the list is lower priority, so it loses --
        // this is what makes the result leftmost-first rather than longest.
        current.resize(i);
        break;
      case Op::Byte:
        if (byte >= 0 && static_cast<uint8_t>(byte) == inst.arg) {
          add(next, seen_next, at + 1, thread.pc + 1, thread.start, at + 1);
        }
        break;
      case Op::Any:
        if (byte >= 0) {
          add(next, seen_next, at + 1, thread.pc + 1, thread.start, at + 1);
        }
        break;
      case Op::Class:
        if (byte >= 0 && classes_[inst.arg][static_cast<size_t>(byte)]) {
          add(next, seen_next, at + 1, thread.pc + 1, thread.start, at + 1);
        }
        break;
      default:
        break; // Zero-width ops never reach a list.
      }
    }

    if (at >= size) {
      break;
    }

    current.swap(next);
    seen_current.swap(seen_next);
  }

  if (found) {
    match_begin = best_begin;
    match_end = best_end;
  }
  return found;
}

bool Regexp::search(const uint8_t *data, size_t size, size_t begin,
                    bool at_file_start, bool at_file_end, size_t &match_begin,
                    size_t &match_end) const {
  return run(data, size, begin, kNone, at_file_start, at_file_end, match_begin,
             match_end);
}

bool Regexp::matchesAt(const uint8_t *data, size_t size, size_t pos,
                       bool at_file_start, bool at_file_end,
                       size_t &match_end) const {
  size_t begin = 0;
  if (!run(data, size, pos, pos, at_file_start, at_file_end, begin,
           match_end)) {
    return false;
  }
  return begin == pos;
}
