#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// A byte pattern, optionally with single-byte wildcards.
//
// Two input syntaxes:
//   de ad be ef   hex bytes, whitespace optional between pairs
//   4f ?? 4f      ?? matches any single byte
//   "PNG"         the bytes of the quoted text, taken literally
//
// Wildcards are what make this useful on structures rather than constants: a
// record whose length field varies still matches around it.
struct SearchPattern {
  std::vector<uint8_t> bytes;
  std::vector<bool> wildcard; // Same length as `bytes`.
  std::string display;        // Echoed in the status bar.
  std::string error;          // Non-empty if parsing failed.

  bool valid() const { return error.empty() && !bytes.empty(); }
  size_t size() const { return bytes.size(); }

  // Does the pattern match the `size()` bytes starting at `data`?
  bool matches_at(const uint8_t *data) const;
};

// Never throws; an unparseable input comes back with `error` set.
SearchPattern parse_pattern(const std::string &input);
