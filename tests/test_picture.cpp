#include "picture.h"
#include "test_harness.h"

#include <set>
#include <string>
#include <vector>

namespace {

// A reader over a fixed blob, standing in for Buffer::blockReader().
BlockReader reader_for(const std::vector<uint8_t> &data) {
  return [&data](size_t offset, uint8_t *dst, size_t n) -> size_t {
    if (offset >= data.size()) {
      return 0;
    }
    const size_t got = std::min(n, data.size() - offset);
    for (size_t i = 0; i < got; ++i) {
      dst[i] = data[offset + i];
    }
    return got;
  };
}

PictureColours distinct_colours() {
  PictureColours colours;
  colours.zero = {10, 0, 0};
  colours.whitespace = {0, 20, 0};
  colours.printable = {0, 0, 30};
  colours.control = {40, 40, 0};
  colours.high = {0, 50, 50};
  return colours;
}

size_t manhattan(size_t x1, size_t y1, size_t x2, size_t y2) {
  const size_t dx = x1 > x2 ? x1 - x2 : x2 - x1;
  const size_t dy = y1 > y2 ? y1 - y2 : y2 - y1;
  return dx + dy;
}

} // namespace

// ------------------------------------------------------------ the curve

// The defining property: the curve visits every cell exactly once.
TEST(hilbert_covers_every_cell_exactly_once) {
  for (const size_t side : {size_t{2}, size_t{4}, size_t{8}, size_t{16},
                            size_t{32}, size_t{64}}) {
    std::set<std::pair<size_t, size_t>> seen;
    for (size_t d = 0; d < side * side; ++d) {
      size_t x = 0, y = 0;
      hilbert_to_xy(side, d, x, y);
      CHECK(x < side);
      CHECK(y < side);
      seen.insert({x, y});
    }
    CHECK_EQ(seen.size(), side * side);
  }
}

// The other defining property, and the one the whole feature rests on:
// consecutive bytes land in adjacent cells. Without it the picture would be
// no better than laying the file out in rows.
TEST(hilbert_steps_to_a_neighbour_every_time) {
  for (const size_t side : {size_t{2}, size_t{4}, size_t{8}, size_t{16},
                            size_t{32}}) {
    size_t previous_x = 0, previous_y = 0;
    hilbert_to_xy(side, 0, previous_x, previous_y);
    for (size_t d = 1; d < side * side; ++d) {
      size_t x = 0, y = 0;
      hilbert_to_xy(side, d, x, y);
      CHECK_EQ(manhattan(previous_x, previous_y, x, y), size_t{1});
      previous_x = x;
      previous_y = y;
    }
  }
}

TEST(hilbert_round_trips) {
  for (const size_t side : {size_t{2}, size_t{4}, size_t{16}, size_t{64}}) {
    for (size_t d = 0; d < side * side; ++d) {
      size_t x = 0, y = 0;
      hilbert_to_xy(side, d, x, y);
      CHECK_EQ(hilbert_from_xy(side, x, y), d);
    }
  }
}

// The order-1 curve, written out. Any change to the rotation logic that keeps
// the properties above but flips the curve would show up here.
TEST(hilbert_order_one_is_the_standard_u) {
  const size_t expected[4][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 0}};
  for (size_t d = 0; d < 4; ++d) {
    size_t x = 0, y = 0;
    hilbert_to_xy(2, d, x, y);
    CHECK_EQ(x, expected[d][0]);
    CHECK_EQ(y, expected[d][1]);
  }
}

// The start and the end of the curve sit in opposite corners of the bottom
// edge, which is what makes the layout stable as the file grows.
TEST(hilbert_starts_and_ends_on_the_same_edge) {
  for (const size_t side : {size_t{4}, size_t{16}, size_t{64}}) {
    size_t x = 0, y = 0;
    hilbert_to_xy(side, 0, x, y);
    CHECK_EQ(x, size_t{0});
    CHECK_EQ(y, size_t{0});

    hilbert_to_xy(side, side * side - 1, x, y);
    CHECK_EQ(x, side - 1);
    CHECK_EQ(y, size_t{0});
  }
}

// ------------------------------------------------------------ the sizing

TEST(picture_side_is_the_largest_power_of_two_that_fits) {
  CHECK_EQ(picture_side_for(0), size_t{0});
  CHECK_EQ(picture_side_for(1), size_t{0});
  CHECK_EQ(picture_side_for(2), size_t{2});
  CHECK_EQ(picture_side_for(3), size_t{2});
  CHECK_EQ(picture_side_for(4), size_t{4});
  CHECK_EQ(picture_side_for(31), size_t{16});
  CHECK_EQ(picture_side_for(32), size_t{32});
  CHECK_EQ(picture_side_for(1000), size_t{512});
}

// ----------------------------------------------------------- the picture

TEST(picture_has_a_cell_for_every_position) {
  const std::vector<uint8_t> data(1024, 'A');
  const Picture picture =
      build_picture(reader_for(data), data.size(), 8, distinct_colours());

  CHECK_EQ(picture.side, size_t{8});
  CHECK_EQ(picture.cells.size(), size_t{64});
  CHECK_EQ(picture.bytes_per_cell, size_t{16});
  for (const PictureCell &cell : picture.cells) {
    CHECK(!cell.blank());
  }
}

TEST(picture_colours_a_uniform_file_uniformly) {
  const std::vector<uint8_t> data(256, 'A'); // Printable.
  const Picture picture =
      build_picture(reader_for(data), data.size(), 4, distinct_colours());

  for (const PictureCell &cell : picture.cells) {
    CHECK_EQ(int(cell.red), 0);
    CHECK_EQ(int(cell.green), 0);
    CHECK_EQ(int(cell.blue), 30); // The printable colour, exactly.
  }
}

// Different regions have to come out different colours, or the picture says
// nothing.
TEST(picture_distinguishes_regions_of_a_file) {
  std::vector<uint8_t> data(256, 0x00);        // Zeroes first...
  for (size_t i = 128; i < 256; ++i) {
    data[i] = 0xFF;                            // ...then high bytes.
  }

  const Picture picture =
      build_picture(reader_for(data), data.size(), 4, distinct_colours());

  size_t x = 0, y = 0;
  CHECK(picture_cell_for(picture, 0, x, y));
  const PictureCell &first = picture.at(x, y);
  CHECK_EQ(int(first.red), 10); // The zero colour.

  CHECK(picture_cell_for(picture, 200, x, y));
  const PictureCell &last = picture.at(x, y);
  CHECK_EQ(int(last.green), 50); // The high colour.
  CHECK(first.red != last.red || first.green != last.green);
}

// A mixed cell averages rather than snapping to whichever class won, so a
// boundary reads as a gradient instead of a hard edge in the wrong place.
TEST(picture_averages_a_mixed_cell) {
  // Eight bytes over a 2x2 grid is two bytes a cell, and each pair here is
  // one zero byte and one high byte.
  std::vector<uint8_t> data(8, 0x00);
  for (size_t i = 1; i < 8; i += 2) {
    data[i] = 0xFF;
  }

  const Picture picture =
      build_picture(reader_for(data), data.size(), 2, distinct_colours());
  CHECK_EQ(picture.bytes_per_cell, size_t{2});

  // zero is (10,0,0) and high is (0,50,50), so the mean is (5,25,25) --
  // neither of the two, which is the point of averaging.
  for (const PictureCell &cell : picture.cells) {
    CHECK_EQ(int(cell.red), 5);
    CHECK_EQ(int(cell.green), 25);
    CHECK_EQ(int(cell.blue), 25);
  }
}

TEST(picture_marks_cells_past_the_end_as_blank) {
  const std::vector<uint8_t> data(4, 'A');
  // 16 cells for 4 bytes: 1 byte each, so 12 cells have nothing to show.
  const Picture picture =
      build_picture(reader_for(data), data.size(), 4, distinct_colours());

  size_t blanks = 0;
  for (const PictureCell &cell : picture.cells) {
    if (cell.blank()) {
      ++blanks;
    }
  }
  CHECK_EQ(blanks, size_t{12});
}

TEST(picture_of_an_empty_file_is_empty) {
  const std::vector<uint8_t> data;
  CHECK(build_picture(reader_for(data), 0, 8, distinct_colours()).empty());
}

TEST(picture_refuses_a_side_that_is_not_a_power_of_two) {
  const std::vector<uint8_t> data(64, 'A');
  CHECK(build_picture(reader_for(data), data.size(), 6, distinct_colours())
            .empty());
  CHECK(build_picture(reader_for(data), data.size(), 0, distinct_colours())
            .empty());
  CHECK(build_picture(reader_for(data), data.size(), 1, distinct_colours())
            .empty());
}

// The last cell has to reach the end of the file, or the tail is invisible.
TEST(picture_covers_the_whole_file) {
  const std::vector<uint8_t> data(1000, 'A'); // Not a multiple of the grid.
  const Picture picture =
      build_picture(reader_for(data), data.size(), 8, distinct_colours());

  size_t covered = 0;
  for (const PictureCell &cell : picture.cells) {
    covered += cell.length;
  }
  CHECK_EQ(covered, data.size());
}

TEST(picture_locates_the_cursor) {
  const std::vector<uint8_t> data(1024, 'A');
  const Picture picture =
      build_picture(reader_for(data), data.size(), 8, distinct_colours());

  size_t x = 0, y = 0;
  CHECK(picture_cell_for(picture, 0, x, y));
  CHECK_EQ(x, size_t{0});
  CHECK_EQ(y, size_t{0});

  // The last byte lands in the last cell of the curve.
  CHECK(picture_cell_for(picture, data.size() - 1, x, y));
  CHECK_EQ(hilbert_from_xy(8, x, y), size_t{63});

  // Past the end of what the picture covers.
  CHECK(!picture_cell_for(picture, data.size() * 100, x, y));
  CHECK(!picture_cell_for(Picture{}, 0, x, y));
}

// A cell may stand for megabytes; reading all of them for a thumbnail would
// be a full pass over the file.
TEST(picture_samples_rather_than_reading_everything) {
  size_t bytes_read = 0;
  const BlockReader counting = [&bytes_read](size_t offset, uint8_t *dst,
                                             size_t n) -> size_t {
    (void)offset;
    for (size_t i = 0; i < n; ++i) {
      dst[i] = 'A';
    }
    bytes_read += n;
    return n;
  };

  const size_t file_size = 64u * 1024 * 1024;
  const Picture picture =
      build_picture(counting, file_size, 8, distinct_colours(), /*sample=*/64);
  CHECK(!picture.empty());
  // 64 cells at 64 bytes apiece, not 64 MiB.
  CHECK_EQ(bytes_read, size_t{64 * 64});
}
