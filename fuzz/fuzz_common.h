#pragma once

#include "reader.h"

#include <cstddef>
#include <cstdint>
#include <string>

// Shared plumbing for the fuzz targets.
//
// hextui exists to be pointed at files somebody else produced, which is
// exactly the threat model a fuzzer is for. Everything under fuzz/ drives one
// of the components that read untrusted bytes: seven hand-written format
// parsers, a Kaitai interpreter, a YAML reader, a regular expression engine,
// and the small text formats hextui reads back from disk.
//
// Every target must be *silent* about what it finds -- a fuzzer measures
// crashes, not opinions -- and must never assert on the content of the
// result. A parser is allowed to reject anything. What it is not allowed to
// do is read out of bounds, loop forever, or exhaust memory.

// A BlockReader over a fixed buffer, standing in for Buffer::blockReader().
inline BlockReader reader_over(const uint8_t *data, size_t size) {
  return [data, size](size_t offset, uint8_t *dst, size_t n) -> size_t {
    if (dst == nullptr || n == 0 || offset >= size) {
      return 0;
    }
    const size_t got = (n < size - offset) ? n : size - offset;
    for (size_t i = 0; i < got; ++i) {
      dst[i] = data[offset + i];
    }
    return got;
  };
}

inline std::string as_string(const uint8_t *data, size_t size) {
  return std::string(reinterpret_cast<const char *>(data), size);
}

// Splits the input in two at the first NUL, so a target that needs a schema
// *and* a file to apply it to can get both from one buffer. Everything before
// the NUL is the first part; everything after is the second. With no NUL, the
// second part is empty.
inline void split_input(const uint8_t *data, size_t size, std::string &first,
                        std::string &second) {
  size_t at = 0;
  while (at < size && data[at] != 0) {
    ++at;
  }
  first = as_string(data, at);
  second = (at < size) ? as_string(data + at + 1, size - at - 1) : std::string();
}
