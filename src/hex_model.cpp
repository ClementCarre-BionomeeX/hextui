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
  loadStructure();
}

void HexModel::loadStructure() {
  structure = parse_structure(buffer.blockReader(), buffer.fileSize());
  // A parsed container is a better description than a signature match, and it
  // is the one that names the variant: "RIFF (WAVE)" rather than "RIFF".
  if (!structure.format.empty()) {
    format_name = structure.format;
  }
}

bool HexModel::openOther(const std::string &path, std::string &error) {
  std::unique_ptr<Buffer> opened;
  try {
    opened = std::make_unique<Buffer>(path, [this]() {
      this->screen.PostEvent(ftxui::Event::Custom);
    });
  } catch (const std::exception &e) {
    error = e.what();
    return false; // The existing comparison, if any, survives.
  }

  other = std::move(opened);
  diff_self.read = buffer.blockReader();
  diff_self.size = buffer.fileSize();
  diff_other.read = other->blockReader();
  diff_other.size = other->fileSize();
  return true;
}

void HexModel::closeOther() {
  other.reset();
  diff_self = DiffFile{};
  diff_other = DiffFile{};
}

void HexModel::refreshMinimap(size_t rows) {
  const size_t size = buffer.fileSize();
  if (rows == minimap_rows && size == minimap_file_size && !minimap.empty()) {
    return;
  }
  minimap_rows = rows;
  minimap_file_size = size;
  minimap = build_minimap(buffer.blockReader(), size, rows);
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

  const size_t measured = rowsPerScreen();
  if (measured != viewport_size) {
    // The box is reflected from the previous frame, and the first one measured
    // is the full-screen "Loading" layout, which is taller than the data pane
    // by the height of the title and status bars. So the first real frame is
    // laid out for too many rows and quietly clipped: the rows past the bottom
    // are computed, and anything scaled to the viewport -- the minimap most
    // visibly -- is drawn to a height the screen does not have.
    //
    // Asking for one more frame settles it. The sequence only shrinks, so it
    // converges rather than oscillating.
    viewport_size = measured;
    screen.PostEvent(ftxui::Event::Custom);
  }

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
