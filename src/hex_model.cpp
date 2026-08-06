#include "hex_model.h"

#include <bit>

HexModel::HexModel(const std::string &filename, ftxui::ScreenInteractive &screen)
    : screen(screen), buffer(filename, [this]() {
        this->screen.PostEvent(ftxui::Event::Custom);
      }) {}

void HexModel::adjustViewport() {
  if (content_box_.y_max <= content_box_.y_min) {
    return; // Box not initialized yet; skip adjustment.
  }

  viewport_size = content_box_.y_max - content_box_.y_min;
  // Two rows go to the border, one to the column ruler.
  viewport_size = viewport_size > 2 ? viewport_size - 2 : 1;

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
