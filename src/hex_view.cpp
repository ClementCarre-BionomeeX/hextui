#include "hex_view.h"
#include "keymap.h"
#include "utils.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <string>

using namespace ftxui;

namespace {

constexpr size_t kGutterDigits = 8; // 32-bit offsets, zero padded.

std::string to_hex(size_t value, int width) {
  std::ostringstream oss;
  oss << std::setw(width) << std::setfill('0') << std::hex << value;
  return oss.str();
}

bool is_printable_ascii(uint8_t byte) { return byte >= 32 && byte <= 126; }

// Colour scheme borrowed from hexyl: once you have seen it, the structure of a
// file is visible before you read a single value.
Color byte_colour(uint8_t byte) {
  if (byte == 0x00) {
    return Color::GrayDark; // Padding and holes.
  }
  if (byte == 0x20 || (byte >= 0x09 && byte <= 0x0D)) {
    return Color::Green; // Whitespace.
  }
  if (byte >= 0x21 && byte <= 0x7E) {
    return Color::Cyan; // Printable ASCII.
  }
  if (byte < 0x20 || byte == 0x7F) {
    return Color::Magenta; // Control bytes.
  }
  return Color::Yellow; // Anything with the high bit set.
}

// Each of these renders one inspector row, or a placeholder when the file does
// not hold enough bytes at `index` for that width.
std::string show_unsigned(const Buffer &buffer, size_t index, size_t width,
                          Endianness order) {
  unsigned char raw[8];
  if (width > sizeof(raw) || !buffer.readAt(index, raw, width)) {
    return "-";
  }
  return std::to_string(load_unsigned(raw, width, order));
}

std::string show_signed(const Buffer &buffer, size_t index, size_t width,
                        Endianness order) {
  unsigned char raw[8];
  if (width > sizeof(raw) || !buffer.readAt(index, raw, width)) {
    return "-";
  }
  return std::to_string(load_signed(raw, width, order));
}

std::string show_float(const Buffer &buffer, size_t index, Endianness order) {
  unsigned char raw[4];
  if (!buffer.readAt(index, raw, sizeof(raw))) {
    return "-";
  }
  return std::to_string(load_float(raw, order));
}

std::string show_double(const Buffer &buffer, size_t index, Endianness order) {
  unsigned char raw[8];
  if (!buffer.readAt(index, raw, sizeof(raw))) {
    return "-";
  }
  return std::to_string(load_double(raw, order));
}

bool read_u16(const Buffer &buffer, size_t index, Endianness order,
              uint16_t &out) {
  unsigned char raw[2];
  if (!buffer.readAt(index, raw, sizeof(raw))) {
    return false;
  }
  out = static_cast<uint16_t>(load_unsigned(raw, sizeof(raw), order));
  return true;
}

} // namespace

bool HexView::isMatch(size_t abs_pos) const {
  if (abs_pos < match_base_) {
    return false;
  }
  const size_t i = abs_pos - match_base_;
  return i < match_mask_.size() && match_mask_[i];
}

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

  const Endianness order = model.endianness;

  // UTF-16 needs the low surrogate too when the first unit is a high one.
  uint16_t cu1 = 0, cu2 = 0;
  std::string utf16_text = "-";
  if (read_u16(model.buffer, index, order, cu1)) {
    const bool is_high_surrogate = (cu1 >= 0xD800 && cu1 <= 0xDBFF);
    if (is_high_surrogate) {
      read_u16(model.buffer, index + 2, order, cu2);
    }
    utf16_text = utf16_to_utf8(cu1, cu2);
  }

  const std::string ascii =
      is_printable_ascii(u8) ? std::string(1, static_cast<char>(u8)) : ".";

  const std::string order_label =
      (order == Endianness::Little) ? "little-endian" : "big-endian";

  return window(
      hbox({text("Inspector:") | bold, filler(),
            text(order_label) | color(Color::Yellow)}),
      vbox({
          text("  uint8: " + std::to_string(u8)),
          text("   int8: " + show_signed(model.buffer, index, 1, order)),
          text(" uint16: " + show_unsigned(model.buffer, index, 2, order)),
          text("  int16: " + show_signed(model.buffer, index, 2, order)),
          text(" uint32: " + show_unsigned(model.buffer, index, 4, order)),
          text("  int32: " + show_signed(model.buffer, index, 4, order)),
          text(" uint64: " + show_unsigned(model.buffer, index, 8, order)),
          text("  int64: " + show_signed(model.buffer, index, 8, order)),
          text("float32: " + show_float(model.buffer, index, order)),
          text("float64: " + show_double(model.buffer, index, order)),
          text("  ascii: " + ascii),
          text(" utf-16: " + utf16_text),
      }));
}

Element HexView::formatRuler() {
  const size_t bytes_per_row = model.bytesPerRow();
  const size_t word_size = model.word_size > 0 ? model.word_size : 1;

  Elements row;
  row.push_back(text(std::string(kGutterDigits, ' ')) | dim);
  row.push_back(text(" "));

  for (size_t i = 0; i < bytes_per_row; ++i) {
    row.push_back(text(to_hex(i % 256, 2)) | dim);
    if ((i + 1) % word_size == 0) {
      row.push_back(text(" "));
    }
  }
  return hbox(row);
}

std::vector<Element> HexView::formatUtf8Row(size_t start, size_t length) {
  std::vector<Element> row;
  row.reserve(length);
  const size_t abs_cursor = model.buffer.getAbsoluteCursor();

  for (size_t i = 0; i < length; ++i) {
    const size_t abs_pos = start + i;

    uint8_t byte = 0;
    if (!model.buffer.byteAt(abs_pos, byte)) {
      row.push_back(text(" ")); // Past EOF: blank rather than a false dot.
      continue;
    }

    const char display_char =
        is_printable_ascii(byte) ? static_cast<char>(byte) : '.';
    auto element = text(std::string(1, display_char));

    element = element | color(model.colour_bytes ? byte_colour(byte)
                                                 : Color::White);
    if (isMatch(abs_pos)) {
      element = element | bgcolor(Color::YellowLight) | color(Color::Black);
    }
    if (abs_pos == abs_cursor) {
      element = element | inverted;
    }
    row.push_back(element);
  }
  return row;
}

std::vector<Element> HexView::formatHexRow(size_t start, size_t length) {
  const size_t word_size = model.word_size > 0 ? model.word_size : 1;

  std::vector<Element> row;
  row.reserve(length + length / word_size + 1);
  const size_t abs_cursor = model.buffer.getAbsoluteCursor();

  for (size_t i = 0; i < length; ++i) {
    const size_t abs_pos = start + i;

    uint8_t byte = 0;
    if (!model.buffer.byteAt(abs_pos, byte)) {
      row.push_back(text("  ")); // Empty space rather than ".."
    } else {
      auto element = text(to_hex(byte, 2));

      element = element | color(model.colour_bytes ? byte_colour(byte)
                                                   : Color::White);
      if (isMatch(abs_pos)) {
        element = element | bgcolor(Color::YellowLight) | color(Color::Black);
      }
      if (abs_pos == abs_cursor) { // Highlight selected byte
        element = element | inverted;
      }
      row.push_back(element);
    }

    // Add extra space every word_size for readability
    if ((i + 1) % word_size == 0) {
      row.push_back(text(" "));
    }
  }
  return row;
}

std::vector<Element> HexView::generate_content() {
  std::vector<Element> rows;
  rows.reserve(model.viewport_size + 1);

  const size_t bytes_per_row = model.bytesPerRow();
  if (bytes_per_row == 0) {
    return rows;
  }

  const size_t visible = model.viewport_size * bytes_per_row;

  // Rebuild the match mask for exactly what is about to be drawn.
  match_base_ = model.viewport_offset;
  match_mask_.assign(visible, false);
  if (model.pattern.valid()) {
    const size_t width = model.pattern.size();
    for (size_t hit :
         model.buffer.matchesInWindow(match_base_, visible, model.pattern)) {
      for (size_t i = 0; i < width; ++i) {
        const size_t pos = hit + i;
        if (pos >= match_base_ && pos - match_base_ < match_mask_.size()) {
          match_mask_[pos - match_base_] = true;
        }
      }
    }
  }

  rows.push_back(formatRuler());

  for (size_t i = model.viewport_offset; i < model.viewport_offset + visible;
       i += bytes_per_row) {
    Elements row;
    row.push_back(text(to_hex(i, kGutterDigits)) | color(Color::GrayDark));
    row.push_back(text(" "));

    std::vector<Element> hex_row = formatHexRow(i, bytes_per_row);
    std::vector<Element> utf8_row = formatUtf8Row(i, bytes_per_row);
    row.insert(row.end(), hex_row.begin(), hex_row.end());
    row.insert(row.end(), utf8_row.begin(), utf8_row.end());

    rows.push_back(hbox(row));
  }
  return rows;
}

std::string HexView::generate_infobar() {
  const size_t file_size = model.buffer.fileSize();

  std::ostringstream status;
  if (file_size == 0) {
    status << "empty";
  } else {
    const size_t cursor = model.buffer.getAbsoluteCursor();
    status << "0x" << to_hex(cursor, 0) << "  " << cursor << " / "
           << (file_size - 1);
  }
  return status.str();
}

Element HexView::helpOverlay() {
  const size_t width = keymap_key_width();

  Elements lines;
  for (const auto &section : keymap()) {
    if (!lines.empty()) {
      lines.push_back(text(""));
    }
    lines.push_back(text(section.title) | bold | color(Color::Yellow));
    for (const auto &binding : section.bindings) {
      lines.push_back(
          hbox({text("  " + binding.keys +
                     std::string(width - binding.keys.size() + 2, ' ')) |
                    color(Color::Cyan),
                text(binding.description)}));
    }
  }
  lines.push_back(text(""));
  lines.push_back(text("  ? or Esc to close") | dim);

  return window(text(" Keys ") | bold, vbox(lines)) | clear_under | center;
}

Element HexView::statusLine() {
  if (model.mode == InputMode::Search) {
    return hbox({
               text(" /") | color(Color::Yellow) | bold,
               text(model.search_input),
               text("_") | blink,
               filler(),
               text(" hex bytes, or \"text\" ") | dim,
           }) |
           size(HEIGHT, EQUAL, 1) | border;
  }

  std::ostringstream command_info;
  if (model.move_count > 0) {
    command_info << model.move_count; // Display number prefix if active
  }
  if (!model.last_command.empty()) {
    command_info << model.last_command; // Show last executed command
  }

  Elements parts;
  parts.push_back(text(" " + command_info.str() + " ") | color(Color::Yellow));

  if (!model.status_message.empty()) {
    parts.push_back(text(model.status_message) | color(Color::Red) | bold);
  } else if (model.pattern.valid()) {
    parts.push_back(text("/" + model.pattern.display) | color(Color::GrayLight));
  }

  parts.push_back(filler());
  parts.push_back(text("?:help ") | dim);
  parts.push_back(text(" " + generate_infobar() + " ") | color(Color::Cyan));

  return hbox(parts) | size(HEIGHT, EQUAL, 1) | border;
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

  const size_t bytes = model.bytesPerRow();
  const size_t viewerwidth =
      kGutterDigits + 1 + bytes * 2 + model.columns + bytes + 2;

  Element main = vbox(Elements{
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

      statusLine(),
  });

  if (model.show_help) {
    return dbox({main, helpOverlay()});
  }
  return main;
}
