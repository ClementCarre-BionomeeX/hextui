#pragma once

#include "reader.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// The whole file as one picture.
//
// File formats have visual signatures. A ZIP is a field of noise with regular
// seams; a bitmap is broad smooth bands; an encrypted or compressed blob is
// featureless static; padding is a flat block; a string table is a solid
// stripe of one colour. You can tell them apart at a glance without decoding
// anything, which is worth having when what you are holding is a `.bin` that
// somebody assured you was a firmware image.
//
// Bytes are laid out along a Hilbert curve rather than in rows. The curve
// keeps neighbours near each other in both directions: a run of similar bytes
// becomes a compact blob instead of a thin line, and a boundary between two
// regions of a file looks like a boundary. This is the layout binvis.io made
// familiar.

// The colour a byte class is drawn in, supplied by the caller so this file
// stays free of FTXUI and of the theme.
struct PictureColours {
  struct Rgb {
    uint8_t red = 0, green = 0, blue = 0;
  };
  Rgb zero;       // 0x00
  Rgb whitespace; // space, tab, the newline family
  Rgb printable;  // the rest of printable ASCII
  Rgb control;    // other bytes below 0x20, and 0x7f
  Rgb high;       // 0x80 and above
};

struct PictureCell {
  uint8_t red = 0, green = 0, blue = 0;
  size_t offset = 0; // First byte this cell stands for.
  size_t length = 0; // 0 when the cell is past the end of the file.

  bool blank() const { return length == 0; }
};

struct Picture {
  size_t side = 0; // Always a power of two: the curve requires it.
  size_t bytes_per_cell = 0;
  std::vector<PictureCell> cells; // side * side, row-major.

  bool empty() const { return cells.empty(); }
  const PictureCell &at(size_t x, size_t y) const {
    return cells[y * side + x];
  }
};

// Largest power of two that is at most `limit`, and at least 2. This is what
// turns an available pane size into a legal curve order.
size_t picture_side_for(size_t limit);

// Walks the file once, sampling up to `sample` bytes per cell. A cell may
// stand for megabytes on a large file, and reading all of them would be a
// full pass for a thumbnail.
Picture build_picture(const BlockReader &read, size_t file_size, size_t side,
                      const PictureColours &colours, size_t sample = 4096);

// Where in the picture a byte offset lands, so the cursor can be marked.
// Returns false when the offset is not in the picture at all.
bool picture_cell_for(const Picture &picture, size_t offset, size_t &x,
                      size_t &y);

// The Hilbert curve itself, exposed because it is the part worth testing
// against a known-good implementation. `side` must be a power of two;
// `d` runs from 0 to side*side - 1.
void hilbert_to_xy(size_t side, size_t d, size_t &x, size_t &y);
size_t hilbert_from_xy(size_t side, size_t x, size_t y);
