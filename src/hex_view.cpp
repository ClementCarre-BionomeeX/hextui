#include "hex_view.h"
#include "utils.h"

#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>

using namespace ftxui;

namespace {

// Renders one fixed-width integer/float at `index`, or a placeholder when the
// file does not hold that many more bytes.
template <typename T> std::string read_as(const Buffer &buffer, size_t index) {
  T value{};
  if (!buffer.readAt(index, &value, sizeof(T))) {
    return "-";
  }
  if constexpr (sizeof(T) == 1) {
    // Avoid std::to_string's character overloads for the 8-bit types.
    return std::to_string(static_cast<int64_t>(value));
  } else {
    return std::to_string(value);
  }
}

bool is_printable_ascii(uint8_t byte) { return byte >= 32 && byte <= 126; }

} // namespace

Element HexView::formatInspector(size_t index) {
  const size_t file_size = model.buffer.fileSize();

  if (file_size == 0) {
    return window(text("Inspector:") | bold, text("  (empty file)"));
  }
  if (index >= file_size) {
    return window(text("Inspector:") | bold, text("  Out of bounds"));
  }

  uint8_t u8 = 0;
  if (!model.buffer.byteAt(index, u8)) {
    return window(text("Inspector:") | bold, text("  (loading)"));
  }

  // UTF-16 needs the low surrogate too when the first unit is a high one.
  uint16_t cu1 = 0, cu2 = 0;
  std::string utf16_text = "-";
  if (model.buffer.readAt(index, &cu1, sizeof(cu1))) {
    const bool is_high_surrogate = (cu1 >= 0xD800 && cu1 <= 0xDBFF);
    if (is_high_surrogate) {
      model.buffer.readAt(index + 2, &cu2, sizeof(cu2));
    }
    utf16_text = utf16_to_utf8(cu1, cu2);
  }

  const std::string ascii =
      is_printable_ascii(u8) ? std::string(1, static_cast<char>(u8)) : ".";

  return window(text("Inspector:") | bold,
                vbox({
                    text("  uint8: " + std::to_string(u8)),
                    text("   int8: " + read_as<int8_t>(model.buffer, index)),
                    text(" uint16: " + read_as<uint16_t>(model.buffer, index)),
                    text("  int16: " + read_as<int16_t>(model.buffer, index)),
                    text(" uint32: " + read_as<uint32_t>(model.buffer, index)),
                    text("  int32: " + read_as<int32_t>(model.buffer, index)),
                    text(" uint64: " + read_as<uint64_t>(model.buffer, index)),
                    text("  int64: " + read_as<int64_t>(model.buffer, index)),
                    text("float32: " + read_as<float>(model.buffer, index)),
                    text("float64: " + read_as<double>(model.buffer, index)),
                    text("  ascii: " + ascii),
                    text(" utf-16: " + utf16_text),
                }));
}

std::vector<Element> HexView::formatUtf8Row(size_t start, size_t length) {
  std::vector<Element> row;
  row.reserve(length);
  const size_t abs_cursor = model.buffer.getAbsoluteCursor();

  for (size_t i = 0; i < length; ++i) {
    const size_t abs_pos = start + i;

    uint8_t byte = 0;
    if (!model.buffer.byteAt(abs_pos, byte)) {
      row.push_back(text(".") | color(Color::GrayDark)); // Out-of-bounds
      continue;
    }

    const char display_char =
        is_printable_ascii(byte) ? static_cast<char>(byte) : '.';
    auto char_element = text(std::string(1, display_char)) | color(Color::White);
    if (abs_pos == abs_cursor) {
      char_element = char_element | inverted;
    }
    row.push_back(char_element);
  }
  return row;
}

std::vector<Element> HexView::formatHexRow(size_t start, size_t length) {
  std::vector<Element> row;
  row.reserve(length + length / (model.word_size ? model.word_size : 1) + 1);
  const size_t abs_cursor = model.buffer.getAbsoluteCursor();

  for (size_t i = 0; i < length; ++i) {
    const size_t abs_pos = start + i;

    uint8_t byte = 0;
    if (!model.buffer.byteAt(abs_pos, byte)) {
      row.push_back(text("  ")); // Empty space rather than ".."
    } else {
      std::ostringstream oss;
      oss << std::setw(2) << std::setfill('0') << std::hex
          << static_cast<int>(byte);

      auto byte_element = text(oss.str());
      if (abs_pos == abs_cursor) { // Highlight selected byte
        byte_element = byte_element | inverted;
      }
      row.push_back(byte_element);
    }

    // Add extra space every word_size for readability
    if (model.word_size > 0 && (i + 1) % model.word_size == 0) {
      row.push_back(text(" "));
    }
  }
  return row;
}

std::vector<Element> HexView::generate_content() {
  std::vector<Element> rows;
  rows.reserve(model.viewport_size);

  const size_t bytes_per_row = model.columns * model.word_size;
  if (bytes_per_row == 0) {
    return rows;
  }

  for (size_t i = model.viewport_offset;
       i < model.viewport_offset + model.viewport_size * bytes_per_row;
       i += bytes_per_row) {
    std::vector<Element> hex_row = formatHexRow(i, bytes_per_row);
    std::vector<Element> utf8_row = formatUtf8Row(i, bytes_per_row);
    hex_row.insert(hex_row.end(), utf8_row.begin(),
                   utf8_row.end()); // Merge both rows
    rows.push_back(hbox(hex_row));
  }
  return rows;
}

std::string HexView::generate_infobar() {
  const size_t file_size = model.buffer.fileSize();

  std::ostringstream status;
  if (file_size == 0) {
    status << "empty";
  } else {
    status << model.buffer.getAbsoluteCursor() << " / " << (file_size - 1);
  }
  return status.str();
}

Element HexView::render() {
  if (model.content_box_.y_max - model.content_box_.y_min <= 0) {
    model.screen.PostEvent(Event::Special("Loading"));
    return vbox({filler(),
                 text("Loading... If you see this message, there is probably "
                      "an error somewhere :)") |
                     bold | center,
                 filler()}) |
           reflect(model.content_box_);
  }

  model.adjustViewport();

  std::ostringstream command_info;
  if (model.move_count > 0) {
    command_info << model.move_count; // Display number prefix if active
  }
  if (!model.last_command.empty()) {
    command_info << model.last_command; // Show last executed command
  }

  const size_t viewerwidth = model.columns * model.word_size * 2 +
                             (model.columns - 1) + 2 +
                             model.columns * model.word_size + 2;

  return vbox(Elements{
      // Top info bar with the file name.
      window(text("File:") | bold, {text(model.buffer.filename() + " ") | bold |
                                    color(Color::Green) | flex}),

      // Main UI
      hbox(Elements{
          window(text("Data:") | bold, vbox(generate_content())) |
              size(WIDTH, EQUAL, static_cast<int>(viewerwidth)) |
              reflect(model.content_box_),
          separator(),
          formatInspector(model.buffer.getAbsoluteCursor()) |
              size(WIDTH, GREATER_THAN, 40) | flex,
      }) | flex,

      // Bottom status bar
      hbox(Elements{
          text(" " + command_info.str() + " ") | color(Color::Yellow),
          filler(),
          text(" " + generate_infobar() + " ") | color(Color::Cyan),
      }) | size(HEIGHT, EQUAL, 1) |
          border,
  });
}
