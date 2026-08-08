#include "picture.h"

#include <algorithm>

namespace {

// The same five classes the hex pane colours by, so the picture and the dump
// agree about what a byte is.
const PictureColours::Rgb &class_of(const PictureColours &colours,
                                    uint8_t byte) {
  if (byte == 0x00) {
    return colours.zero;
  }
  if (byte == 0x20 || (byte >= 0x09 && byte <= 0x0D)) {
    return colours.whitespace;
  }
  if (byte >= 0x21 && byte <= 0x7E) {
    return colours.printable;
  }
  if (byte < 0x20 || byte == 0x7F) {
    return colours.control;
  }
  return colours.high;
}

} // namespace

// Rotates a quadrant, which is what makes the curve continuous across the
// joins between them. Straight from the standard formulation.
namespace {
void rotate(size_t n, size_t &x, size_t &y, size_t rx, size_t ry) {
  if (ry == 0) {
    if (rx == 1) {
      x = n - 1 - x;
      y = n - 1 - y;
    }
    std::swap(x, y);
  }
}
} // namespace

void hilbert_to_xy(size_t side, size_t d, size_t &x, size_t &y) {
  x = 0;
  y = 0;
  size_t t = d;
  for (size_t s = 1; s < side; s *= 2) {
    const size_t rx = 1 & (t / 2);
    const size_t ry = 1 & (t ^ rx);
    rotate(s, x, y, rx, ry);
    x += s * rx;
    y += s * ry;
    t /= 4;
  }
}

size_t hilbert_from_xy(size_t side, size_t x, size_t y) {
  size_t d = 0;
  for (size_t s = side / 2; s > 0; s /= 2) {
    const size_t rx = (x & s) > 0 ? 1 : 0;
    const size_t ry = (y & s) > 0 ? 1 : 0;
    d += s * s * ((3 * rx) ^ ry);
    rotate(side, x, y, rx, ry);
  }
  return d;
}

size_t picture_side_for(size_t limit) {
  if (limit < 2) {
    return 0;
  }
  size_t side = 2;
  while (side * 2 <= limit) {
    side *= 2;
  }
  return side;
}

Picture build_picture(const BlockReader &read, size_t file_size, size_t side,
                      const PictureColours &colours, size_t sample) {
  Picture picture;
  if (side < 2 || file_size == 0 || sample == 0 || !read) {
    return picture;
  }
  // A power of two, or the curve is not defined.
  if ((side & (side - 1)) != 0) {
    return picture;
  }

  const size_t count = side * side;
  picture.side = side;
  picture.cells.assign(count, PictureCell{});

  // Round up, so the last cell reaches the end of the file rather than
  // leaving a tail the picture never shows.
  const size_t per_cell = (file_size + count - 1) / count;
  picture.bytes_per_cell = per_cell;

  std::vector<uint8_t> scratch(std::min(sample, per_cell));

  for (size_t d = 0; d < count; ++d) {
    size_t x = 0, y = 0;
    hilbert_to_xy(side, d, x, y);
    PictureCell &cell = picture.cells[y * side + x];

    cell.offset = d * per_cell;
    if (cell.offset >= file_size) {
      continue; // Past the end: blank, not an invented colour.
    }
    cell.length = std::min(per_cell, file_size - cell.offset);

    const size_t want = std::min(scratch.size(), cell.length);
    const size_t got = want == 0 ? 0 : read(cell.offset, scratch.data(), want);
    if (got == 0) {
      cell.length = 0;
      continue;
    }

    // The mean of the class colours. Averaging rather than taking the most
    // common one is what makes a mixed region read as mixed instead of
    // snapping to whichever class happened to win.
    size_t red = 0, green = 0, blue = 0;
    for (size_t i = 0; i < got; ++i) {
      const PictureColours::Rgb &rgb = class_of(colours, scratch[i]);
      red += rgb.red;
      green += rgb.green;
      blue += rgb.blue;
    }
    cell.red = static_cast<uint8_t>(red / got);
    cell.green = static_cast<uint8_t>(green / got);
    cell.blue = static_cast<uint8_t>(blue / got);
  }

  return picture;
}

bool picture_cell_for(const Picture &picture, size_t offset, size_t &x,
                      size_t &y) {
  if (picture.empty() || picture.bytes_per_cell == 0) {
    return false;
  }
  const size_t d = offset / picture.bytes_per_cell;
  if (d >= picture.side * picture.side) {
    return false;
  }
  hilbert_to_xy(picture.side, d, x, y);
  return true;
}
