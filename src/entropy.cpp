#include "entropy.h"

#include <cmath>

double shannon_entropy(const unsigned char *data, size_t size) {
  if (data == nullptr || size == 0) {
    return 0.0;
  }

  size_t counts[256] = {0};
  for (size_t i = 0; i < size; ++i) {
    ++counts[data[i]];
  }

  double bits = 0.0;
  for (size_t count : counts) {
    if (count == 0) {
      continue;
    }
    const double p = static_cast<double>(count) / static_cast<double>(size);
    bits -= p * std::log2(p);
  }

  // A short range cannot reach 8 bits however random it is, but normalising
  // by the theoretical maximum keeps the scale comparable between rows.
  return bits / 8.0;
}
