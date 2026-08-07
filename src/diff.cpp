#include "diff.h"

#include <algorithm>
#include <vector>

namespace {

constexpr size_t kBlock = 1u << 16;

// Fills `dst` with `n` bytes from `file`, zeroing whatever lies past its end
// so the comparison below never reads uninitialised memory. Bytes past EOF are
// only ever compared against offsets the callers have already ruled out.
void read_padded(const DiffFile &file, size_t offset, uint8_t *dst, size_t n) {
  const size_t got = file.read(offset, dst, n);
  if (got < n) {
    std::fill(dst + got, dst + n, uint8_t{0});
  }
}

// The first offset in [begin, end) where the two files hold different bytes.
// Both files must extend to `end`.
bool scan_forward(const DiffFile &a, const DiffFile &b, size_t begin,
                  size_t end, size_t &out) {
  std::vector<uint8_t> left(kBlock), right(kBlock);

  for (size_t pos = begin; pos < end;) {
    const size_t want = std::min(kBlock, end - pos);
    read_padded(a, pos, left.data(), want);
    read_padded(b, pos, right.data(), want);

    const auto mismatch =
        std::mismatch(left.begin(), left.begin() + static_cast<long>(want),
                      right.begin());
    if (mismatch.first != left.begin() + static_cast<long>(want)) {
      out = pos + static_cast<size_t>(mismatch.first - left.begin());
      return true;
    }
    pos += want;
  }
  return false;
}

// The last such offset in [begin, end).
bool scan_backward(const DiffFile &a, const DiffFile &b, size_t begin,
                   size_t end, size_t &out) {
  std::vector<uint8_t> left(kBlock), right(kBlock);

  size_t pos = end;
  while (pos > begin) {
    const size_t want = std::min(kBlock, pos - begin);
    const size_t start = pos - want;
    read_padded(a, start, left.data(), want);
    read_padded(b, start, right.data(), want);

    for (size_t i = want; i > 0; --i) {
      if (left[i - 1] != right[i - 1]) {
        out = start + i - 1;
        return true;
      }
    }
    pos = start;
  }
  return false;
}

} // namespace

bool next_difference(const DiffFile &a, const DiffFile &b, size_t from,
                     size_t &out) {
  const size_t shared = std::min(a.size, b.size);
  const size_t total = std::max(a.size, b.size);

  if (from >= total) {
    return false;
  }
  // Past the end of the shorter file everything differs, so there is nothing
  // left to scan for.
  if (from >= shared) {
    out = from;
    return true;
  }
  if (scan_forward(a, b, from, shared, out)) {
    return true;
  }
  if (shared < total) {
    out = shared;
    return true;
  }
  return false;
}

bool previous_difference(const DiffFile &a, const DiffFile &b, size_t before,
                         size_t &out) {
  const size_t shared = std::min(a.size, b.size);
  const size_t total = std::max(a.size, b.size);

  const size_t limit = std::min(before, total);
  if (limit == 0) {
    return false;
  }
  if (limit > shared) {
    out = limit - 1;
    return true;
  }
  return scan_backward(a, b, 0, limit, out);
}

size_t count_differences(const DiffFile &a, const DiffFile &b, size_t start,
                         size_t length) {
  const size_t shared = std::min(a.size, b.size);
  const size_t total = std::max(a.size, b.size);

  if (start >= total || length == 0) {
    return 0;
  }
  const size_t end = std::min(start + length, total);
  size_t differing = 0;

  // The stretch only one file reaches.
  if (end > shared) {
    differing += end - std::max(start, shared);
  }

  const size_t compare_end = std::min(end, shared);
  std::vector<uint8_t> left(kBlock), right(kBlock);
  for (size_t pos = start; pos < compare_end;) {
    const size_t want = std::min(kBlock, compare_end - pos);
    read_padded(a, pos, left.data(), want);
    read_padded(b, pos, right.data(), want);
    for (size_t i = 0; i < want; ++i) {
      if (left[i] != right[i]) {
        ++differing;
      }
    }
    pos += want;
  }
  return differing;
}
