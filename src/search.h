#pragma once

#include "regexp.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Half-open [begin, end). A regex match has no fixed width, so what the
// highlighter needs is the extent, not a start and an assumed length.
struct ByteRange {
  size_t begin = 0;
  size_t end = 0;

  size_t length() const { return end - begin; }
};

// A query typed at the `/` prompt.
//
// Three input syntaxes:
//   de ad be ef   hex bytes, whitespace optional between pairs
//   4f ?? 4f      ?? matches any single byte
//   "PNG"         the bytes of the quoted text, taken literally
//   re:[a-z]+     a regular expression over the bytes (see regexp.h)
//
// Wildcards are what make the hex form useful on structures rather than
// constants: a record whose length field varies still matches around it. The
// regex form is for the other direction -- pulling every version string, path
// or URL out of a binary without leaving the viewer for `strings`.
struct SearchPattern {
  std::vector<uint8_t> bytes;
  std::vector<bool> wildcard; // Same length as `bytes`.
  std::string display;        // Echoed in the status bar.
  std::string error;          // Non-empty if parsing failed.

  // Set only for the `re:` form. Shared rather than held by value because a
  // SearchPattern is copied freely and a compiled program is not worth
  // copying; it is never mutated after parse_pattern returns.
  std::shared_ptr<const Regexp> regex;

  bool isRegex() const { return regex != nullptr; }
  bool valid() const {
    return error.empty() && (isRegex() || !bytes.empty());
  }

  // Width of a literal pattern. Meaningless for a regex, whose matches vary;
  // callers must ask isRegex() first.
  size_t size() const { return bytes.size(); }

  // How far past its start a match can possibly reach. This is what the
  // block-at-a-time whole-file scan overlaps its reads by.
  size_t maxWidth() const {
    return isRegex() ? Regexp::kMaxMatch : bytes.size();
  }

  // Does the pattern match the `size()` bytes starting at `data`? Literal
  // patterns only.
  bool matches_at(const uint8_t *data) const;
};

// Never throws; an unparseable input comes back with `error` set.
SearchPattern parse_pattern(const std::string &input);
