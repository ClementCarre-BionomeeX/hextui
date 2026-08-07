#include "diff.h"
#include "test_harness.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace {

std::vector<uint8_t> bytes_of(const std::string &text) {
  return std::vector<uint8_t>(text.begin(), text.end());
}

DiffFile file_over(const std::vector<uint8_t> &data) {
  DiffFile file;
  file.size = data.size();
  file.read = [&data](size_t offset, uint8_t *dst, size_t n) -> size_t {
    if (offset >= data.size()) {
      return 0;
    }
    const size_t want = std::min(n, data.size() - offset);
    std::memcpy(dst, data.data() + offset, want);
    return want;
  };
  return file;
}

} // namespace

TEST(identical_files_have_no_differences) {
  const auto left = bytes_of("hello world");
  const auto right = bytes_of("hello world");

  size_t at = 0;
  CHECK(!next_difference(file_over(left), file_over(right), 0, at));
  CHECK(!previous_difference(file_over(left), file_over(right), left.size(), at));
  CHECK_EQ(count_differences(file_over(left), file_over(right), 0, 100),
           size_t{0});
}

TEST(next_difference_finds_the_first_one) {
  const auto left = bytes_of("hello world");
  const auto right = bytes_of("hellO world");

  size_t at = 0;
  CHECK(next_difference(file_over(left), file_over(right), 0, at));
  CHECK_EQ(at, size_t{4});

  // Starting past it finds nothing further.
  CHECK(!next_difference(file_over(left), file_over(right), 5, at));
}

TEST(previous_difference_searches_backwards) {
  const auto left = bytes_of("abcdefgh");
  const auto right = bytes_of("aXcdeYgh");

  size_t at = 0;
  CHECK(previous_difference(file_over(left), file_over(right), 8, at));
  CHECK_EQ(at, size_t{5});

  // `before` is exclusive, so searching before 5 finds the earlier one.
  CHECK(previous_difference(file_over(left), file_over(right), 5, at));
  CHECK_EQ(at, size_t{1});

  CHECK(!previous_difference(file_over(left), file_over(right), 1, at));
}

// A truncated file differs from its original from the truncation point on;
// reporting "identical" for the shared prefix would be misleading.
TEST(a_shorter_file_differs_past_its_end) {
  const auto full = bytes_of("abcdefgh");
  const auto truncated = bytes_of("abcd");

  size_t at = 0;
  CHECK(next_difference(file_over(full), file_over(truncated), 0, at));
  CHECK_EQ(at, size_t{4});

  // The same answer whichever way round the two are given.
  CHECK(next_difference(file_over(truncated), file_over(full), 0, at));
  CHECK_EQ(at, size_t{4});

  CHECK_EQ(count_differences(file_over(full), file_over(truncated), 0, 8),
           size_t{4});
}

TEST(previous_difference_reports_the_tail_of_a_longer_file) {
  const auto full = bytes_of("abcdefgh");
  const auto truncated = bytes_of("abcd");

  size_t at = 0;
  CHECK(previous_difference(file_over(full), file_over(truncated), 8, at));
  CHECK_EQ(at, size_t{7});
}

TEST(count_differences_is_bounded_by_the_window) {
  const auto left = bytes_of("aaaaaaaaaa");
  const auto right = bytes_of("bbbbbaaaaa");

  CHECK_EQ(count_differences(file_over(left), file_over(right), 0, 10),
           size_t{5});
  CHECK_EQ(count_differences(file_over(left), file_over(right), 0, 3),
           size_t{3});
  CHECK_EQ(count_differences(file_over(left), file_over(right), 5, 5),
           size_t{0});
  // A window starting past the end of both files covers nothing.
  CHECK_EQ(count_differences(file_over(left), file_over(right), 100, 10),
           size_t{0});
}

// The scan reads in blocks; a difference that lands exactly on a block edge is
// where an off-by-one in the loop would show up.
TEST(differences_are_found_across_block_boundaries) {
  const size_t block = 1u << 16;
  std::vector<uint8_t> left(block * 2 + 10, 0x41);
  std::vector<uint8_t> right = left;

  right[block] = 0x42;
  right[block - 1] = 0x42;

  size_t at = 0;
  CHECK(next_difference(file_over(left), file_over(right), 0, at));
  CHECK_EQ(at, block - 1);

  CHECK(next_difference(file_over(left), file_over(right), block, at));
  CHECK_EQ(at, block);

  CHECK(previous_difference(file_over(left), file_over(right), left.size(), at));
  CHECK_EQ(at, block);

  CHECK_EQ(count_differences(file_over(left), file_over(right), 0, left.size()),
           size_t{2});
}

TEST(two_empty_files_are_identical) {
  const std::vector<uint8_t> empty;
  size_t at = 0;
  CHECK(!next_difference(file_over(empty), file_over(empty), 0, at));
  CHECK(!previous_difference(file_over(empty), file_over(empty), 0, at));
}
