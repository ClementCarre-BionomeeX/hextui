#include "inspect.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace {

// Copies `n` bytes into host order, so the trailing memcpy is meaningful
// whichever way round this machine happens to be.
template <typename T> T load_native(const unsigned char *raw, Endianness order) {
  unsigned char tmp[sizeof(T)];
  std::memcpy(tmp, raw, sizeof(T));

  const bool want_little = (order == Endianness::Little);
  const bool host_little = (std::endian::native == std::endian::little);
  if (want_little != host_little) {
    std::reverse(tmp, tmp + sizeof(T));
  }

  T value{};
  std::memcpy(&value, tmp, sizeof(T));
  return value;
}

} // namespace

uint64_t load_unsigned(const unsigned char *raw, size_t n, Endianness order) {
  uint64_t value = 0;
  for (size_t i = 0; i < n; ++i) {
    // Walk from the most significant byte to the least.
    const size_t index = (order == Endianness::Little) ? (n - 1 - i) : i;
    value = (value << 8) | static_cast<uint64_t>(raw[index]);
  }
  return value;
}

int64_t load_signed(const unsigned char *raw, size_t n, Endianness order) {
  uint64_t value = load_unsigned(raw, n, order);

  if (n < sizeof(uint64_t) && n > 0) {
    const uint64_t sign_bit = uint64_t{1} << (n * 8 - 1);
    if (value & sign_bit) {
      value |= ~((uint64_t{1} << (n * 8)) - 1); // Sign-extend.
    }
  }
  // Well defined as a modular conversion since C++20.
  return static_cast<int64_t>(value);
}

float load_float(const unsigned char *raw, Endianness order) {
  return load_native<float>(raw, order);
}

double load_double(const unsigned char *raw, Endianness order) {
  return load_native<double>(raw, order);
}
