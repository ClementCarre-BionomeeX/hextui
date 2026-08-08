#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// A small regular expression engine over raw bytes.
//
// Not <regex>. Two reasons, and neither is invented-here: std::regex is built
// for text in a locale and hextui searches bytes, and its backtracking matcher
// has no bound on the work a hostile or merely careless pattern can cause. A
// hex viewer is routinely pointed at files someone else produced.
//
// This is a Pike VM: the program runs every alternative in lockstep, one pass
// over the input, so matching is O(input x program) with no backtracking and
// nothing to abort. `a*a*a*a*b` against a megabyte of `a` is uneventful.
//
// The dialect, in full:
//   .          any byte
//   [a-z] [^…] classes, with ranges and the escapes below
//   \d \w \s   and \D \W \S, ASCII definitions
//   \xNN       one byte by hex value
//   \n \r \t \0 \\ and \ before any punctuation
//   * + ? {m} {m,} {m,n}   greedy; suffix another ? to make them lazy
//   |          alternation
//   ( … )      grouping, no capture -- the extent of the whole match is all
//              a search needs
//   ^ $        the start and the end of the *file*. There are no lines in a
//              binary, and pretending otherwise would be a worse lie than
//              saying so.
//   (?i)       leading flag: match ASCII letters case-insensitively
//
// What it does not have: backreferences and lookaround, both of which are
// what force an engine back into exponential territory.
class Regexp {
public:
  // Longest match this engine will report. A pattern like `.*` would
  // otherwise have no bound at all, and the whole-file search needs a maximum
  // width to overlap its blocks by.
  static constexpr size_t kMaxMatch = 4096;

  // Compiles `pattern`. On failure `ok()` is false and `error()` says why;
  // the object is safe to use, it simply never matches.
  explicit Regexp(const std::string &pattern);

  bool ok() const { return error_.empty(); }
  const std::string &error() const { return error_; }

  // Leftmost match in `data`, preferring the alternatives written first, as
  // Perl and Python do. `begin` is where to start looking.
  //
  // `at_file_start` / `at_file_end` say whether `data` really is the start and
  // end of the file, which is what `^` and `$` test: a block in the middle of
  // a file must not pretend to be either.
  //
  // Returns false when there is no match. On success `match_begin` and
  // `match_end` are byte offsets into `data`, end exclusive.
  bool search(const uint8_t *data, size_t size, size_t begin,
              bool at_file_start, bool at_file_end, size_t &match_begin,
              size_t &match_end) const;

  // Does a match start exactly at `pos`? For tinting what is on screen.
  bool matchesAt(const uint8_t *data, size_t size, size_t pos,
                 bool at_file_start, bool at_file_end, size_t &match_end) const;

private:
  enum class Op : uint8_t {
    Byte,     // Match one byte, `arg`.
    Any,      // Match any byte.
    Class,    // Match a byte in the set at `arg`.
    Split,    // Try `x` first, then `y`.
    Jump,     // Continue at `x`.
    FileStart,// Zero-width: only at offset 0 of the file.
    FileEnd,  // Zero-width: only at the end of the file.
    Match,    // Done.
  };

  struct Inst {
    Op op = Op::Match;
    uint8_t arg = 0; // Byte, or index into `classes_`.
    size_t x = 0;
    size_t y = 0;
  };

  // 256-bit membership, one per Class instruction.
  using ByteClass = std::vector<bool>;

  std::vector<Inst> program_;
  std::vector<ByteClass> classes_;
  std::string error_;
  bool ignore_case_ = false;

  friend struct RegexpCompiler;

  // Shared by search() and matchesAt(): `anchor_at` is npos for a free search.
  bool run(const uint8_t *data, size_t size, size_t begin, size_t anchor_at,
           bool at_file_start, bool at_file_end, size_t &match_begin,
           size_t &match_end) const;
};
