#pragma once

#include "reader.h"

#include <cstddef>
#include <vector>

// One row of the minimap: the whole file squeezed into the height of the
// screen, so the shape of a file is visible without scrolling through it.
struct MinimapCell {
  size_t offset = 0;  // First byte this row stands for.
  size_t length = 0;  // How many bytes it stands for.
  double entropy = 0; // 0..1, over the sampled bytes only.
  bool blank = true;  // Nothing could be read for this row.
};

// Builds `rows` cells spanning [0, file_size).
//
// Each row reads at most `sample` bytes rather than everything it represents:
// on a large file the map would otherwise cost a full read every time the
// terminal is resized, and a sample is enough to place the boundary between
// text, padding and compressed data.
std::vector<MinimapCell> build_minimap(const BlockReader &read,
                                       size_t file_size, size_t rows,
                                       size_t sample = 512);

// Row of the map that `offset` falls in. Returns 0 for an empty map.
size_t minimap_row_for(const std::vector<MinimapCell> &cells, size_t offset);
