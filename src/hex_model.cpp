#include "hex_model.h"
#include "magic.h"

#include <algorithm>
#include <bit>

HexModel::HexModel(const std::string &filename, ftxui::ScreenInteractive &screen)
    : screen(screen), buffer(filename, [this]() {
        this->screen.PostEvent(ftxui::Event::Custom);
      }) {
  // 264 bytes covers every signature we know, including tar's at offset 257.
  const std::vector<uint8_t> head = buffer.readRange(0, 264);
  format_name = identify_format(head.data(), head.size());
}

bool HexModel::selectionRange(size_t &begin, size_t &end) const {
  if (!selecting) {
    return false;
  }
  const size_t cursor = buffer.getAbsoluteCursor();
  begin = std::min(selection_anchor, cursor);
  end = std::max(selection_anchor, cursor);
  return true;
}

size_t HexModel::rowsPerScreen() const {
  const int height = content_box_.y_max - content_box_.y_min;
  if (height > 2) {
    // Two rows go to the border, one to the column ruler.
    return static_cast<size_t>(height - 2);
  }
  return viewport_size > 0 ? viewport_size : 1;
}

void HexModel::scrollTo(size_t row_offset) {
  const size_t bytes_per_row = bytesPerRow();
  if (bytes_per_row == 0) {
    return;
  }
  viewport_offset = (row_offset / bytes_per_row) * bytes_per_row;
}

void HexModel::adjustViewport() {
  if (content_box_.y_max <= content_box_.y_min) {
    return; // Box not initialized yet; skip adjustment.
  }

  viewport_size = rowsPerScreen();

  const size_t bytes_per_row = bytesPerRow();
  if (bytes_per_row == 0) {
    return;
  }

  // Round the on-screen byte count up to a power of two, so the three-chunk
  // window Buffer keeps resident always covers at least a full screen.
  const size_t number_of_char = bytes_per_row * viewport_size;
  buffer.setChunkSize(std::bit_ceil(number_of_char));

  const size_t cursor_row = buffer.getAbsoluteCursor() / bytes_per_row;
  const size_t viewport_row_start = viewport_offset / bytes_per_row;
  const size_t viewport_row_end = viewport_row_start + viewport_size;

  if (cursor_row < viewport_row_start) {
    viewport_offset = cursor_row * bytes_per_row;
  } else if (cursor_row >= viewport_row_end) {
    viewport_offset = (cursor_row - (viewport_size - 1)) * bytes_per_row;
  }
}
