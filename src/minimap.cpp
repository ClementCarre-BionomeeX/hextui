#include "minimap.h"
#include "entropy.h"

#include <algorithm>
#include <vector>

std::vector<MinimapCell> build_minimap(const BlockReader &read,
                                       size_t file_size, size_t rows,
                                       size_t sample) {
  std::vector<MinimapCell> cells;
  if (rows == 0 || file_size == 0 || sample == 0) {
    return cells;
  }

  cells.reserve(rows);

  // Round up, so the last row reaches the end of the file rather than leaving
  // a tail the map never covers.
  const size_t per_row = (file_size + rows - 1) / rows;
  std::vector<uint8_t> scratch(sample);

  for (size_t i = 0; i < rows; ++i) {
    MinimapCell cell;
    cell.offset = i * per_row;
    if (cell.offset >= file_size) {
      cells.push_back(cell); // Past the end: a blank row, not a fake reading.
      continue;
    }
    cell.length = std::min(per_row, file_size - cell.offset);

    const size_t want = std::min(sample, cell.length);
    const size_t got = read(cell.offset, scratch.data(), want);
    if (got == 0) {
      cells.push_back(cell);
      continue;
    }

    cell.entropy = shannon_entropy(scratch.data(), got);
    cell.blank = false;
    cells.push_back(cell);
  }
  return cells;
}

size_t minimap_row_for(const std::vector<MinimapCell> &cells, size_t offset) {
  if (cells.empty()) {
    return 0;
  }
  for (size_t i = 0; i < cells.size(); ++i) {
    if (cells[i].length > 0 && offset < cells[i].offset + cells[i].length) {
      return i;
    }
  }
  return cells.size() - 1;
}
