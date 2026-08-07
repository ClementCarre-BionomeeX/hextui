#include "buffer.h"
#include "test_harness.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

// Files larger than 4 GiB, where a 32-bit offset would wrap.
//
// The windowed reader is built for this, but "built for" is not "shown to".
// A sparse file costs no disk space and exercises the arithmetic for real.

namespace {

// Creates a sparse file of `size` bytes with known bytes at known offsets.
// Returns false when the filesystem will not oblige, in which case the test
// says so rather than failing.
bool make_sparse(const std::filesystem::path &path, uintmax_t size) {
  {
    std::ofstream create(path, std::ios::binary | std::ios::trunc);
    if (!create) {
      return false;
    }
  }

  std::error_code code;
  std::filesystem::resize_file(path, size, code);
  if (code) {
    std::filesystem::remove(path, code);
    return false;
  }

  // A marker right at the end, past where a 32-bit offset could reach.
  std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
  if (!file) {
    std::filesystem::remove(path, code);
    return false;
  }
  file.seekp(static_cast<std::streamoff>(size - 4));
  const char marker[4] = {'E', 'N', 'D', '!'};
  file.write(marker, sizeof(marker));
  file.close();

  return std::filesystem::file_size(path, code) == size && !code;
}

} // namespace

TEST(a_file_larger_than_four_gigabytes_is_readable_at_both_ends) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "hextui-huge-test.bin";
  constexpr uintmax_t kSize = 5ull * 1024 * 1024 * 1024; // 5 GiB

  std::error_code code;
  std::filesystem::remove(path, code);

  if (!make_sparse(path, kSize)) {
    // No sparse file support, or no room: report rather than fail.
    std::cerr << "  SKIP  cannot create a 5 GiB sparse file here\n";
    return;
  }

  {
    Buffer buffer(path.string(), [] {});
    CHECK_EQ(buffer.fileSize(), static_cast<size_t>(kSize));

    // The marker sits at 5 GiB - 4, well past 0xFFFFFFFF.
    const size_t marker = static_cast<size_t>(kSize) - 4;
    CHECK(marker > 0xFFFFFFFFull);

    buffer.moveTo(marker);
    CHECK_EQ(buffer.getAbsoluteCursor(), marker);

    uint8_t byte = 0;
    CHECK(buffer.byteAt(marker, byte));
    CHECK_EQ(static_cast<char>(byte), 'E');

    unsigned char four[4] = {0, 0, 0, 0};
    CHECK(buffer.readAt(marker, four, 4));
    CHECK_EQ(static_cast<char>(four[3]), '!');

    // goEnd lands on the last byte, not past it and not wrapped.
    buffer.goEnd();
    CHECK_EQ(buffer.getAbsoluteCursor(), static_cast<size_t>(kSize) - 1);

    // And back to the start without the window losing its place.
    buffer.goHome();
    CHECK_EQ(buffer.getAbsoluteCursor(), size_t{0});
    CHECK(buffer.byteAt(0, byte));
    CHECK_EQ(byte, uint8_t{0});

    // A read straight from disk at a high offset.
    const std::vector<uint8_t> tail = buffer.readRange(marker, 4);
    CHECK_EQ(tail.size(), size_t{4});
    CHECK_EQ(static_cast<char>(tail[0]), 'E');
  }

  std::filesystem::remove(path, code);
}

TEST(searching_a_huge_file_finds_a_match_past_four_gigabytes) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "hextui-huge-search.bin";
  constexpr uintmax_t kSize = 5ull * 1024 * 1024 * 1024;

  std::error_code code;
  std::filesystem::remove(path, code);

  if (!make_sparse(path, kSize)) {
    std::cerr << "  SKIP  cannot create a 5 GiB sparse file here\n";
    return;
  }

  {
    Buffer buffer(path.string(), [] {});
    const SearchPattern pattern = parse_pattern("\"END!\"");
    CHECK(pattern.valid());

    // Started near the end on purpose. Scanning all 5 GiB would prove the same
    // thing and take minutes under a sanitizer; every offset in play here is
    // already past 4 GiB, which is what the arithmetic has to survive.
    const size_t from = static_cast<size_t>(kSize) - (1u << 20);
    CHECK(from > 0xFFFFFFFFull);

    size_t hit = 0;
    CHECK(buffer.findNext(from, pattern, hit));
    CHECK_EQ(hit, static_cast<size_t>(kSize) - 4);

    // And backwards from the very end, which is where a reverse scan would
    // underflow if it were computing with 32 bits.
    size_t back = 0;
    CHECK(buffer.findPrev(static_cast<size_t>(kSize) - 1, pattern, back));
    CHECK_EQ(back, static_cast<size_t>(kSize) - 4);
  }

  std::filesystem::remove(path, code);
}
