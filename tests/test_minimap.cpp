#include "minimap.h"
#include "test_harness.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace {

BlockReader reader_over(const std::vector<uint8_t> &data) {
  return [&data](size_t offset, uint8_t *dst, size_t n) -> size_t {
    if (offset >= data.size()) {
      return 0;
    }
    const size_t want = std::min(n, data.size() - offset);
    std::memcpy(dst, data.data() + offset, want);
    return want;
  };
}

} // namespace

TEST(minimap_covers_the_whole_file) {
  const std::vector<uint8_t> data(1000, 0x00);
  const auto cells = build_minimap(reader_over(data), data.size(), 10);

  CHECK_EQ(cells.size(), size_t{10});
  CHECK_EQ(cells.front().offset, size_t{0});

  // Every byte belongs to exactly one row, and the last row reaches the end.
  size_t covered = 0;
  for (const auto &cell : cells) {
    covered += cell.length;
  }
  CHECK_EQ(covered, data.size());
  CHECK_EQ(cells.back().offset + cells.back().length, data.size());
}

TEST(minimap_rounds_up_so_no_tail_is_lost) {
  // 1001 bytes over 10 rows does not divide evenly.
  const std::vector<uint8_t> data(1001, 0x00);
  const auto cells = build_minimap(reader_over(data), data.size(), 10);

  size_t covered = 0;
  for (const auto &cell : cells) {
    covered += cell.length;
  }
  CHECK_EQ(covered, data.size());
}

TEST(minimap_separates_padding_from_random_data) {
  std::vector<uint8_t> data(2000, 0x00);
  // The second half is high-entropy; a linear congruential sequence is enough
  // to look random to a byte histogram.
  uint32_t state = 12345;
  for (size_t i = 1000; i < data.size(); ++i) {
    state = state * 1103515245u + 12345u;
    data[i] = static_cast<uint8_t>(state >> 16);
  }

  const auto cells = build_minimap(reader_over(data), data.size(), 4);
  CHECK_EQ(cells.size(), size_t{4});

  // Padding reads flat, noise reads high; the point of the map is that these
  // two do not look alike.
  CHECK(cells[0].entropy < 0.1);
  CHECK(cells[3].entropy > 0.7);
}

TEST(minimap_handles_degenerate_input) {
  const std::vector<uint8_t> data(100, 0x41);

  CHECK(build_minimap(reader_over(data), 0, 10).empty());
  CHECK(build_minimap(reader_over(data), data.size(), 0).empty());

  // More rows than bytes: the extra rows are blank rather than fabricated.
  const auto cells = build_minimap(reader_over(data), data.size(), 200);
  CHECK_EQ(cells.size(), size_t{200});
  CHECK(!cells[0].blank);
  CHECK(cells[150].blank);
  CHECK_EQ(cells[150].length, size_t{0});
}

TEST(minimap_row_lookup_finds_the_covering_row) {
  const std::vector<uint8_t> data(1000, 0x00);
  const auto cells = build_minimap(reader_over(data), data.size(), 10);

  CHECK_EQ(minimap_row_for(cells, 0), size_t{0});
  CHECK_EQ(minimap_row_for(cells, 99), size_t{0});
  CHECK_EQ(minimap_row_for(cells, 100), size_t{1});
  CHECK_EQ(minimap_row_for(cells, 999), size_t{9});

  // Past the end clamps to the last row rather than running off it.
  CHECK_EQ(minimap_row_for(cells, 5000), size_t{9});
  CHECK_EQ(minimap_row_for({}, 0), size_t{0});
}
