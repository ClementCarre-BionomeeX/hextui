#include "hex_view.h"
#include "entropy.h"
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
// file is visible before you read a single value. Every colour is a name the
// config file may replace; the fallback here is what ships.
Color byte_colour(const Theme &theme, uint8_t byte) {
  if (byte == 0x00) {
    return colour_or(theme.zero, Color::GrayDark); // Padding and holes.
  }
  if (byte == 0x20 || (byte >= 0x09 && byte <= 0x0D)) {
    return colour_or(theme.whitespace, Color::Green);
  }
  if (byte >= 0x21 && byte <= 0x7E) {
    return colour_or(theme.printable, Color::Cyan);
  }
  if (byte < 0x20 || byte == 0x7F) {
    return colour_or(theme.control, Color::Magenta);
  }
  return colour_or(theme.high, Color::Yellow); // The high bit set.
}

// Each of these renders one inspector row, or a placeholder when the file does
// not hold enough bytes at `index` for that width.
std::string show_unsigned(const Buffer &buffer, size_t index, size_t width,
                          Endianness order, NumberBase base) {
  unsigned char raw[8];
  if (width > sizeof(raw) || !buffer.readAt(index, raw, width)) {
    return "-";
  }
  return format_unsigned(load_unsigned(raw, width, order), base);
}

std::string show_signed(const Buffer &buffer, size_t index, size_t width,
                        Endianness order, NumberBase base) {
  unsigned char raw[8];
  if (width > sizeof(raw) || !buffer.readAt(index, raw, width)) {
    return "-";
  }
  return format_signed(load_signed(raw, width, order), base);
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

std::string show_half(const Buffer &buffer, size_t index, Endianness order) {
  unsigned char raw[2];
  if (!buffer.readAt(index, raw, sizeof(raw))) {
    return "-";
  }
  return std::to_string(load_float16(raw, order));
}

std::string show_guid(const Buffer &buffer, size_t index, Endianness order) {
  unsigned char raw[16];
  if (!buffer.readAt(index, raw, sizeof(raw))) {
    return "-";
  }
  return format_guid(raw, order);
}

std::string show_leb128(const Buffer &buffer, size_t index) {
  unsigned char raw[10];
  size_t available = 0;
  // LEB128 is variable width, so take whatever is there up to the maximum.
  for (size_t n = sizeof(raw); n > 0; --n) {
    if (buffer.readAt(index, raw, n)) {
      available = n;
      break;
    }
  }
  if (available == 0) {
    return "-";
  }

  uint64_t value = 0;
  size_t used = 0;
  if (!decode_leb128(raw, available, value, used)) {
    return "-";
  }
  return std::to_string(value) + " (" + std::to_string(used) + "B)";
}

std::string show_time(const std::string &formatted) {
  return formatted.empty() ? "-" : formatted;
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

// Eight levels of block, so a column of these reads as a bar chart.
const char *entropy_glyph(double level) {
  static const char *kBlocks[] = {" ", "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
  int index = static_cast<int>(level * 8.0 + 0.5);
  index = std::clamp(index, 0, 8);
  return kBlocks[index];
}

Color entropy_colour(const Theme &theme, double level) {
  if (level >= 0.90) {
    return colour_or(theme.entropy_high, Color::Red); // Compressed, encrypted.
  }
  if (level >= 0.65) {
    return colour_or(theme.entropy_mid, Color::Yellow);
  }
  if (level >= 0.30) {
    return colour_or(theme.entropy_low, Color::Green); // Text-ish.
  }
  return colour_or(theme.entropy_flat, Color::GrayDark); // Padding.
}

} // namespace

bool HexView::isMatch(size_t abs_pos) const {
  if (abs_pos < match_base_) {
    return false;
  }
  const size_t i = abs_pos - match_base_;
  return i < match_mask_.size() && match_mask_[i];
}

bool HexView::isSelected(size_t abs_pos) const {
  size_t begin = 0, end = 0;
  if (!model.selectionRange(begin, end)) {
    return false;
  }
  return abs_pos >= begin && abs_pos <= end;
}

bool HexView::isDifferent(size_t abs_pos) const {
  if (abs_pos < match_base_) {
    return false;
  }
  const size_t i = abs_pos - match_base_;
  return i < diff_mask_.size() && diff_mask_[i];
}

bool HexView::isInCursorField(size_t abs_pos) const {
  return field_end_ > field_begin_ && abs_pos >= field_begin_ &&
         abs_pos < field_end_;
}

Element HexView::decorateByte(Element element, uint8_t byte,
                              size_t abs_pos) const {
  const Theme &theme = model.config.theme;
  element = element | color(model.colour_bytes ? byte_colour(theme, byte)
                                               : Color::White);
  // Least specific first, so the more urgent styling wins the pixel: the
  // enclosing field, then a difference, then the selection, then a search
  // match, and the cursor last of all.
  if (isInCursorField(abs_pos)) {
    element = element | underlined;
  }
  // An annotated range is dim-tinted: present enough to see the extent of what
  // you wrote down, quiet enough not to fight the search and diff colours.
  if (model.noteAt(abs_pos) != nullptr) {
    element = element | bgcolor(colour_or(theme.note, Color::Purple));
  }
  if (isDifferent(abs_pos)) {
    element = element | bgcolor(colour_or(theme.diff, Color::Red)) |
              color(Color::White);
  }
  if (isSelected(abs_pos)) {
    element = element | bgcolor(colour_or(theme.selection, Color::Blue)) |
              color(Color::White);
  }
  if (isMatch(abs_pos)) {
    element = element | bgcolor(colour_or(theme.match, Color::YellowLight)) |
              color(Color::Black);
  }
  if (abs_pos == model.buffer.getAbsoluteCursor()) {
    element = element | inverted;
  }
  return element;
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
  const NumberBase base = model.number_base;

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

  // Timestamps: a uint32 that looks like noise is very often a date.
  std::string unix_time = "-", file_time = "-", dos_time = "-";
  unsigned char wide[8];
  if (model.buffer.readAt(index, wide, 4)) {
    const uint32_t v = static_cast<uint32_t>(load_unsigned(wide, 4, order));
    unix_time = show_time(format_unix_time(static_cast<int64_t>(v)));
    dos_time = show_time(format_dos_time(v));
  }
  if (model.buffer.readAt(index, wide, 8)) {
    file_time = show_time(format_filetime(load_unsigned(wide, 8, order)));
  }

  const std::string order_label =
      (order == Endianness::Little) ? "LE" : "BE";

  Elements rows = {
          text("   uint8: " + format_unsigned(u8, base)),
          text("    int8: " + show_signed(model.buffer, index, 1, order, base)),
          text("  uint16: " + show_unsigned(model.buffer, index, 2, order, base)),
          text("   int16: " + show_signed(model.buffer, index, 2, order, base)),
          text("  uint32: " + show_unsigned(model.buffer, index, 4, order, base)),
          text("   int32: " + show_signed(model.buffer, index, 4, order, base)),
          text("  uint64: " + show_unsigned(model.buffer, index, 8, order, base)),
          text("   int64: " + show_signed(model.buffer, index, 8, order, base)),
          separator(),
          text(" float16: " + show_half(model.buffer, index, order)),
          text(" float32: " + show_float(model.buffer, index, order)),
          text(" float64: " + show_double(model.buffer, index, order)),
          text("  leb128: " + show_leb128(model.buffer, index)),
          separator(),
          text("    unix: " + unix_time),
          text("filetime: " + file_time),
          text(" dostime: " + dos_time),
          separator(),
          text("    guid: " + show_guid(model.buffer, index, order)),
          text("   ascii: " + ascii),
          text("  utf-16: " + utf16_text),
  };

  if (model.diffing()) {
    rows.push_back(separator());
    rows.push_back(diffRow(index));
  }

  return window(
      hbox({text("Inspector:") | bold, filler(),
            text(order_label + " " + number_base_name(base)) |
                color(Color::Yellow)}),
      vbox(rows));
}

// The byte the other file holds here, when there is one to compare against.
Element HexView::diffRow(size_t index) {
  uint8_t theirs = 0;
  const size_t got = model.diff_other.read(index, &theirs, 1);
  if (got == 0) {
    return text("   other: (past the end of that file)") | color(Color::Red);
  }

  uint8_t mine = 0;
  const bool same = model.buffer.byteAt(index, mine) && mine == theirs;
  const std::string shown =
      to_hex(theirs, 2) +
      (is_printable_ascii(theirs)
           ? std::string(" '") + static_cast<char>(theirs) + "'"
           : "");
  return text("   other: " + shown) |
         color(same ? Color::Green : Color::Red);
}

// The whole file, drawn along a Hilbert curve in half-block characters.
//
// A half block is two picture rows in one terminal row: the glyph's upper
// half takes the foreground colour and its lower half the background, which
// doubles the vertical resolution for free and makes the cells square-ish
// rather than twice as tall as they are wide.
Element HexView::picturePane() {
  const int width = picture_box_.x_max - picture_box_.x_min + 1;
  const int height = picture_box_.y_max - picture_box_.y_min + 1;

  // Two rows of picture per row of text, less the border and the caption.
  const int usable_rows = height - 4;
  const size_t limit =
      (width <= 2 || usable_rows <= 1)
          ? 0
          : std::min(static_cast<size_t>(width - 2),
                     static_cast<size_t>(usable_rows) * 2);
  const size_t side = picture_side_for(limit);

  if (side == 0) {
    // The box is reflected from the previous frame; on the very first one
    // there is no size yet. Asking for another settles it, exactly as the
    // viewport does.
    model.screen.PostEvent(Event::Custom);
    return window(text(" Picture ") | bold, text(" measuring…") | dim);
  }

  model.refreshPicture(side);
  const Picture &picture = model.picture;
  if (picture.empty()) {
    return window(text(" Picture ") | bold, text(" (empty file)") | dim);
  }

  size_t cursor_x = 0, cursor_y = 0;
  const bool have_cursor = picture_cell_for(
      picture, model.buffer.getAbsoluteCursor(), cursor_x, cursor_y);

  Elements rows;
  for (size_t y = 0; y + 1 < picture.side; y += 2) {
    Elements cells;
    for (size_t x = 0; x < picture.side; ++x) {
      const PictureCell &top = picture.at(x, y);
      const PictureCell &bottom = picture.at(x, y + 1);

      Color top_colour = top.blank()
                             ? Color::Default
                             : Color::RGB(top.red, top.green, top.blue);
      Color bottom_colour =
          bottom.blank() ? Color::Default
                         : Color::RGB(bottom.red, bottom.green, bottom.blue);

      // Where the cursor is matters more than what colour that cell was.
      // Explicit RGB rather than Color::White: every other cell in the grid
      // is truecolor, and a palette entry here would be whatever the terminal
      // theme happens to call white, which may be one of the byte classes.
      if (have_cursor && cursor_x == x) {
        if (cursor_y == y) {
          top_colour = Color::RGB(255, 255, 255);
        } else if (cursor_y == y + 1) {
          bottom_colour = Color::RGB(255, 255, 255);
        }
      }

      cells.push_back(text("▀") | color(top_colour) | bgcolor(bottom_colour));
    }
    rows.push_back(hbox(std::move(cells)));
  }

  std::ostringstream caption;
  caption << " " << picture.side << "x" << picture.side << ", "
          << picture.bytes_per_cell << " bytes a cell";

  rows.push_back(text(""));
  rows.push_back(text(caption.str()) | dim);
  rows.push_back(text(" ▀ cursor in white · colours as the dump") | dim);

  return window(text(" Picture ") | bold, vbox(std::move(rows)));
}

Element HexView::formatStructure(size_t index) {
  if (model.structure.empty()) {
    return window(text("Structure:") | bold,
                  vbox({text("  no parser recognised this file"),
                        text("  (PNG, JPEG, GIF, ELF, ZIP, RIFF, BMP)") | dim,
                        text(""), text("  s returns to the inspector") | dim}));
  }

  const Field *current = field_at(model.structure, index);

  // Scroll the list so the field under the cursor stays visible: a PNG with a
  // hundred chunks would otherwise show only the first screenful for ever.
  const auto &fields = model.structure.fields;
  size_t current_row = 0;
  for (size_t i = 0; i < fields.size(); ++i) {
    if (&fields[i] == current) {
      current_row = i;
      break;
    }
  }

  const int height = model.content_box_.y_max - model.content_box_.y_min;
  const size_t visible =
      height > 4 ? static_cast<size_t>(height - 4) : size_t{16};
  size_t first = 0;
  if (current_row >= visible / 2) {
    first = current_row - visible / 2;
  }
  if (first + visible > fields.size()) {
    first = (fields.size() > visible) ? fields.size() - visible : 0;
  }

  Elements lines;
  for (size_t i = first; i < fields.size() && i < first + visible; ++i) {
    const Field &field = fields[i];

    std::string label(static_cast<size_t>(field.depth) * 2, ' ');
    label += field.name;
    if (!field.value.empty()) {
      label += ": " + field.value;
    }

    Elements parts = {
        text(to_hex(field.offset, 6)) | color(Color::GrayDark),
        text(" "),
        text(label),
    };

    // A checksum field says whether it agrees with the bytes it covers.
    const ChecksumCheck *check = model.checkAt(field.offset);
    if (check != nullptr) {
      parts.push_back(
          check->ok()
              ? text(" ✓") | color(Color::Green) | bold
              : text(" ✗ computed " + to_hex(check->computed, 8)) |
                    color(Color::Red) | bold);
    }

    Element line = hbox(parts);
    if (&field == current) {
      line = line | inverted;
    } else if (field.depth == 0) {
      line = line | bold;
    }
    lines.push_back(line);
  }

  if (!model.structure.note.empty()) {
    lines.push_back(separator());
    lines.push_back(text(" " + model.structure.note) | color(Color::Yellow));
  }

  return window(hbox({text("Structure:") | bold, filler(),
                      text(model.structure.format) | color(Color::Yellow)}),
                vbox(lines));
}

Element HexView::minimapCell(size_t row_index) {
  if (row_index >= model.minimap.size()) {
    return text(" ");
  }
  const MinimapCell &cell = model.minimap[row_index];
  if (cell.blank) {
    return text(" ");
  }

  // The stretch of the file currently on screen is marked, so the map doubles
  // as a scrollbar.
  const size_t visible_begin = model.viewport_offset;
  const size_t visible_end =
      visible_begin + model.viewport_size * model.bytesPerRow();
  const bool on_screen = cell.offset < visible_end &&
                         cell.offset + cell.length > visible_begin;

  const size_t cursor = model.buffer.getAbsoluteCursor();
  const bool has_cursor =
      cursor >= cell.offset && cursor < cell.offset + cell.length;

  Element element = text(entropy_glyph(cell.entropy)) |
                    color(entropy_colour(model.config.theme, cell.entropy));
  if (on_screen) {
    element = element | bgcolor(Color::GrayDark);
  }
  if (has_cursor) {
    element = element | inverted;
  }
  return element;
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

  for (size_t i = 0; i < length; ++i) {
    const size_t abs_pos = start + i;

    uint8_t byte = 0;
    if (!model.buffer.byteAt(abs_pos, byte)) {
      row.push_back(text(" ")); // Past EOF: blank rather than a false dot.
      continue;
    }

    const char display_char =
        is_printable_ascii(byte) ? static_cast<char>(byte) : '.';
    row.push_back(
        decorateByte(text(std::string(1, display_char)), byte, abs_pos));
  }
  return row;
}

std::vector<Element> HexView::formatHexRow(size_t start, size_t length) {
  const size_t word_size = model.word_size > 0 ? model.word_size : 1;

  std::vector<Element> row;
  row.reserve(length + length / word_size + 1);

  for (size_t i = 0; i < length; ++i) {
    const size_t abs_pos = start + i;

    uint8_t byte = 0;
    if (!model.buffer.byteAt(abs_pos, byte)) {
      row.push_back(text("  ")); // Empty space rather than ".."
    } else {
      row.push_back(decorateByte(text(to_hex(byte, 2)), byte, abs_pos));
    }

    // Add extra space every word_size for readability
    if ((i + 1) % word_size == 0) {
      row.push_back(text(" "));
    }
  }
  return row;
}

Element HexView::entropyCell(size_t row_start, size_t length) {
  // Measured over a window starting at the row, not over the row itself: a
  // 16-byte sample can hold at most 4 bits of entropy, so per-row readings
  // would squash text and random data into the same glyph. 256 bytes is
  // enough for the distinction to appear.
  constexpr size_t kWindow = 256;
  (void)length;

  uint8_t scratch[kWindow];
  const size_t got = model.buffer.copyFromWindow(row_start, kWindow, scratch);
  if (got < 8) {
    return text(" "); // Too little data to say anything honest.
  }

  const double level = shannon_entropy(scratch, got);
  return text(entropy_glyph(level)) |
         color(entropy_colour(model.config.theme, level));
}

std::vector<Element> HexView::generate_content() {
  std::vector<Element> rows;
  rows.reserve(model.viewport_size + 1);

  const size_t bytes_per_row = model.bytesPerRow();
  if (bytes_per_row == 0) {
    return rows;
  }

  const size_t visible = model.viewport_size * bytes_per_row;
  const size_t file_size = model.buffer.fileSize();

  // Rebuild the match mask for exactly what is about to be drawn.
  match_base_ = model.viewport_offset;
  match_mask_.assign(visible, false);
  if (model.pattern.valid()) {
    for (const ByteRange &hit :
         model.buffer.matchesInWindow(match_base_, visible, model.pattern)) {
      for (size_t pos = hit.begin; pos < hit.end; ++pos) {
        if (pos >= match_base_ && pos - match_base_ < match_mask_.size()) {
          match_mask_[pos - match_base_] = true;
        }
      }
    }
  }

  // And the diff mask, from one read of each file rather than one per byte.
  diff_mask_.assign(model.diffing() ? visible : 0, false);
  if (model.diffing()) {
    std::vector<uint8_t> mine(visible, 0), theirs(visible, 0);
    const size_t got_mine =
        model.diff_self.read(match_base_, mine.data(), visible);
    const size_t got_theirs =
        model.diff_other.read(match_base_, theirs.data(), visible);
    for (size_t i = 0; i < visible; ++i) {
      const bool have_mine = i < got_mine;
      const bool have_theirs = i < got_theirs;
      if (!have_mine && !have_theirs) {
        break; // Past the end of both: nothing to disagree about.
      }
      diff_mask_[i] =
          (have_mine != have_theirs) || (mine[i] != theirs[i]);
    }
  }

  // The field the cursor sits in, underlined across the whole row.
  field_begin_ = field_end_ = 0;
  if (!model.structure.empty()) {
    const Field *field =
        field_at(model.structure, model.buffer.getAbsoluteCursor());
    if (field != nullptr) {
      field_begin_ = field->offset;
      field_end_ = field->offset + field->length;
    }
  }

  const bool show_marks = !model.marks.all().empty();

  {
    Elements header;
    if (model.show_minimap) {
      header.push_back(text(" "));
      header.push_back(text(" "));
    }
    if (model.show_entropy) {
      header.push_back(text(" ") | dim);
      header.push_back(text(" "));
    }
    if (show_marks) {
      header.push_back(text(" "));
    }
    header.push_back(formatRuler());
    rows.push_back(hbox(header));
  }

  size_t row_index = 0;
  for (size_t i = model.viewport_offset; i < model.viewport_offset + visible;
       i += bytes_per_row, ++row_index) {
    Elements row;

    if (model.show_minimap) {
      row.push_back(minimapCell(row_index));
      row.push_back(text(" "));
    }

    if (model.show_entropy) {
      row.push_back(entropyCell(i, bytes_per_row));
      row.push_back(text(" "));
    }

    // A mark anywhere in this row shows its letter beside the offset.
    if (show_marks) {
      char letter = 0;
      for (size_t k = 0; k < bytes_per_row && letter == 0; ++k) {
        letter = model.marks.at(i + k);
      }
      row.push_back(letter != 0
                        ? text(std::string(1, letter)) | color(Color::Magenta) |
                              bold
                        : text(" "));
    }

    // Rows entirely past EOF get a blank gutter: an offset that does not
    // exist in the file should not be printed as though it does.
    if (i < file_size) {
      row.push_back(text(to_hex(i, kGutterDigits)) | color(Color::GrayDark));
    } else {
      row.push_back(text(std::string(kGutterDigits, ' ')));
    }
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
    return status.str();
  }

  size_t begin = 0, end = 0;
  if (model.selectionRange(begin, end)) {
    status << "sel " << (end - begin + 1) << "B  ";
  }

  const size_t cursor = model.buffer.getAbsoluteCursor();
  status << "0x" << to_hex(cursor, 0) << "  " << cursor << " / "
         << (file_size - 1);
  return status.str();
}

Element HexView::helpOverlay() {
  // Split against the terminal we actually have: two rows for the window's
  // border, two for the blank line and the closing hint, and one of slack so
  // a page never sits flush against the edge.
  const int height = model.screen.dimy();
  const size_t room = height > 9 ? static_cast<size_t>(height - 5) : 6;

  const std::vector<HelpPage> pages = paginate_help(help_pages(), room);
  if (pages.empty()) {
    return window(text(" Help ") | bold, text(" nothing to show"));
  }
  // The controller wraps `<` and `>` around this.
  model.help_page_count = pages.size();

  const size_t index = model.help_page % pages.size();
  const HelpPage &page = pages[index];
  const size_t width = help_left_width(page);

  Elements lines;
  for (const HelpSection &section : page.sections) {
    if (!lines.empty()) {
      lines.push_back(text(""));
    }
    if (!section.title.empty()) {
      lines.push_back(text(section.title) | bold | color(Color::Yellow));
    }
    for (const HelpRow &row : section.rows) {
      if (row.isProse()) {
        // Indented to the same margin as the descriptions beside it, so a
        // paragraph and a table on the same page share a left edge.
        lines.push_back(text("  " + row.right));
        continue;
      }
      lines.push_back(
          hbox({text("  " + row.left +
                     std::string(width - row.left.size() + 2, ' ')) |
                    color(Color::Cyan),
                text(row.right)}));
    }
  }

  lines.push_back(text(""));
  lines.push_back(text("  ? or Esc to close") | dim);

  // The page indicator lives in the title, not at the foot. The foot is the
  // first thing to be clipped when a page is taller than the terminal, and
  // the one line that must survive is the one saying other pages exist.
  const std::string heading =
      " " + page.title + "   < > " + std::to_string(index + 1) + "/" +
      std::to_string(pages.size()) + " ";

  return window(text(heading) | bold, vbox(lines)) | clear_under | center;
}

Element HexView::marksOverlay() {
  Elements lines;

  lines.push_back(text("Marks") | bold | color(Color::Yellow));
  if (model.marks.all().empty()) {
    lines.push_back(text("  none set -- ma sets mark a, 'a jumps to it") | dim);
  } else {
    for (const auto &entry : model.marks.all()) {
      lines.push_back(hbox({
          text(std::string("  ") + entry.first + "  ") | color(Color::Cyan),
          text("0x" + to_hex(entry.second, 8) + "  " +
               std::to_string(entry.second)),
      }));
    }
  }

  lines.push_back(text(""));
  lines.push_back(text("Jump list") | bold | color(Color::Yellow));
  const auto &jumps = model.jumps.entries();
  if (jumps.empty()) {
    lines.push_back(text("  empty") | dim);
  } else {
    for (size_t i = 0; i < jumps.size(); ++i) {
      // The marker shows where Ctrl-O and Tab would move from.
      const bool here = (i == model.jumps.position());
      lines.push_back(
          hbox({text(here ? "  > " : "    ") | color(Color::Green),
                text("0x" + to_hex(jumps[i], 8) + "  " +
                     std::to_string(jumps[i]))}));
    }
  }

  lines.push_back(text(""));
  lines.push_back(text("Notes") | bold | color(Color::Yellow));
  if (model.notes.empty()) {
    lines.push_back(text("  none -- :note <text> annotates the selection") |
                    dim);
  } else {
    for (const Note &note : model.notes) {
      lines.push_back(hbox({
          text("  " + to_hex(note.begin, 6) + "-" + to_hex(note.end, 6) + "  ") |
              color(Color::Cyan),
          text(note.text),
      }));
    }
    if (!model.sidecar_path.empty()) {
      lines.push_back(text("  saved in " + model.sidecar_path) | dim);
    }
  }

  lines.push_back(text(""));
  lines.push_back(text("  Esc to close") | dim);
  return window(text(" Marks and notes ") | bold, vbox(lines)) | clear_under |
         center;
}

Element HexView::verifyOverlay() {
  Elements lines;

  if (model.checksums.empty()) {
    lines.push_back(
        text("  nothing here carries a checksum hextui can recompute") | dim);
    lines.push_back(text(""));
    lines.push_back(
        text("  PNG chunk CRCs and stored ZIP entries are checkable;") | dim);
    lines.push_back(
        text("  a deflated entry would have to be inflated first.") | dim);
  } else {
    for (const ChecksumCheck &check : model.checksums) {
      const bool ok = check.ok();
      lines.push_back(hbox({
          text(ok ? "  ok   " : "  FAIL ") |
              color(ok ? Color::Green : Color::Red) | bold,
          text(to_hex(check.offset, 6) + "  ") | color(Color::GrayDark),
          text(check.name + "  "),
          text("stored " + to_hex(check.stored, 8)) |
              color(ok ? Color::GrayLight : Color::Red),
          text(ok ? "" : "  computed " + to_hex(check.computed, 8)) |
              color(Color::Yellow),
      }));
    }
    lines.push_back(text(""));
    lines.push_back(text("  " + checksum_summary(model.checksums)) | bold);
  }

  lines.push_back(text(""));
  lines.push_back(text("  Esc to close") | dim);
  return window(text(" Checksums ") | bold, vbox(lines)) | clear_under | center;
}

Element HexView::hashOverlay() {
  const Digests &d = model.digests;
  const DigestCheck &check = model.digest_check;

  // The algorithm that was checked is highlighted, so the eye lands on the
  // line that was actually compared rather than on all four.
  const auto row = [&check](const char *label, DigestAlgorithm algorithm,
                            const std::string &value) {
    const bool checked = check.ran && check.algorithm == algorithm;
    Element line = hbox({text(std::string("  ") + label) | color(Color::Cyan),
                         text(value)});
    if (checked) {
      line = line | bold |
             color(check.matched ? Color::Green : Color::Red);
    }
    return line;
  };

  Elements lines = {
      hbox({text("  scope   ") | color(Color::Cyan), text(model.digest_scope)}),
      hbox({text("  bytes   ") | color(Color::Cyan),
            text(std::to_string(d.bytes))}),
      text(""),
      row("crc32   ", DigestAlgorithm::Crc32, d.crc32),
      row("md5     ", DigestAlgorithm::Md5, d.md5),
      row("sha1    ", DigestAlgorithm::Sha1, d.sha1),
      row("sha256  ", DigestAlgorithm::Sha256, d.sha256),
  };

  if (check.ran) {
    lines.push_back(text(""));
    if (check.matched) {
      lines.push_back(hbox({text("  ✓ MATCH  ") | bold | color(Color::Green),
                            text(check.source.empty()
                                     ? std::string("agrees with the digest given")
                                     : "agrees with " + check.source)}));
    } else {
      // A mismatch gets the loudest treatment in the program, and prints the
      // digest that was expected: the useful question after a failure is
      // "then what file *is* this", and that needs both numbers side by side.
      lines.push_back(hbox({text("  ✗ MISMATCH  ") | bold | inverted |
                                color(Color::Red),
                            text(check.source.empty()
                                     ? std::string("")
                                     : " against " + check.source)}));
      lines.push_back(
          hbox({text("  expected  ") | color(Color::Cyan),
                text(check.expected) | color(Color::Red)}));
    }
  }

  lines.push_back(text(""));
  lines.push_back(text("  # or Esc to close") | dim);

  return window(text(" Digests ") | bold, vbox(lines)) | clear_under | center;
}

Element HexView::statusLine() {
  if (model.mode == InputMode::Search || model.mode == InputMode::Command) {
    const bool searching = (model.mode == InputMode::Search);
    const std::string sigil = searching ? " /" : " :";
    const LineEditor &line =
        searching ? model.search_line : model.command_line;
    const std::string hint =
        searching ? " hex bytes, \"text\" or re:<expr> "
                  : " Tab completes  ↑ recalls ";

    // The caret sits *in* the text now, so the line is drawn in three pieces
    // with the character under it inverted. An empty tail still needs a cell
    // to invert, or the caret vanishes at the end of the line.
    const std::string before = line.text().substr(0, line.caret());
    std::string under = " ";
    std::string after;
    if (line.caret() < line.text().size()) {
      size_t next = line.caret() + 1;
      while (next < line.text().size() &&
             (static_cast<unsigned char>(line.text()[next]) & 0xC0) == 0x80) {
        ++next;
      }
      under = line.text().substr(line.caret(), next - line.caret());
      after = line.text().substr(next);
    }

    Element prompt = hbox({
                         text(sigil) | color(Color::Yellow) | bold,
                         text(before),
                         text(under) | inverted,
                         text(after),
                         filler(),
                         text(hint) | dim,
                     }) |
                     size(HEIGHT, EQUAL, 1) | border;

    // Tab found several candidates: show them rather than beeping.
    if (!model.completions.empty()) {
      std::string joined;
      for (const std::string &candidate : model.completions) {
        if (!joined.empty()) {
          joined += "  ";
        }
        joined += candidate;
        if (joined.size() > 300) { // One line's worth is a hint, not a listing.
          joined += " …";
          break;
        }
      }
      return vbox({text(" " + joined) | dim | size(HEIGHT, EQUAL, 1), prompt});
    }
    return prompt;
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

  if (model.pending_mark) {
    parts.push_back(text("m…") | color(Color::Magenta) | bold);
  } else if (model.pending_jump) {
    parts.push_back(text("'…") | color(Color::Magenta) | bold);
  } else if (!model.status_message.empty()) {
    parts.push_back(text(model.status_message) | color(Color::Red) | bold);
  } else if (model.selecting) {
    parts.push_back(text("VISUAL") | color(Color::Blue) | bold);
  } else if (model.noteAt(model.buffer.getAbsoluteCursor()) != nullptr) {
    // What you wrote about this byte outranks what the format says it is.
    parts.push_back(
        text("note: " + model.noteAt(model.buffer.getAbsoluteCursor())->text) |
        color(Color::Magenta));
  } else if (!model.structure.empty()) {
    // The field under the cursor, which is the whole point of having parsed
    // the file: it answers "what am I looking at" without a second pane.
    const std::string path =
        field_path(model.structure, model.buffer.getAbsoluteCursor());
    if (!path.empty()) {
      parts.push_back(text(path) | color(Color::GrayLight));
    }
  } else if (model.pattern.valid()) {
    parts.push_back(text("/" + model.pattern.display) | color(Color::GrayLight));
  }

  parts.push_back(filler());

  if (model.diffing()) {
    const size_t differing = count_differences(
        model.diff_self, model.diff_other, model.viewport_offset,
        model.viewport_size * model.bytesPerRow());
    parts.push_back(text(" " + std::to_string(differing) + " diff ") |
                    color(differing > 0 ? Color::Red : Color::Green));
  }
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

  if (model.show_minimap) {
    model.refreshMinimap(model.viewport_size);
  }

  const size_t bytes = model.bytesPerRow();
  size_t viewerwidth =
      kGutterDigits + 1 + bytes * 2 + model.columns + bytes + 2;
  if (model.show_entropy) {
    viewerwidth += 2;
  }
  if (model.show_minimap) {
    viewerwidth += 2;
  }
  if (!model.marks.all().empty()) {
    viewerwidth += 1;
  }

  Elements title;
  title.push_back(text((model.display_name.empty() ? model.buffer.filename()
                                                   : model.display_name) +
                       " ") |
                  bold | color(Color::Green));
  if (!model.format_name.empty()) {
    title.push_back(text("· " + model.format_name) | color(Color::Yellow));
  }
  if (model.diffing()) {
    title.push_back(text("  vs " + model.other->filename()) |
                    color(Color::Red));
  }
  title.push_back(filler());

  const size_t cursor = model.buffer.getAbsoluteCursor();
  Element side;
  switch (model.side_pane) {
  case SidePane::Structure:
    side = formatStructure(cursor);
    break;
  case SidePane::Picture:
    side = picturePane();
    break;
  case SidePane::Inspector:
    side = formatInspector(cursor);
    break;
  }

  Element main = vbox(Elements{
      // Top info bar with the file name and what we think it is.
      window(text("File:") | bold, hbox(title)),

      // Main UI
      hbox(Elements{
          window(text("Data:") | bold, vbox(generate_content())) |
              size(WIDTH, EQUAL, static_cast<int>(viewerwidth)) |
              reflect(model.content_box_),
          separator(),
          side | size(WIDTH, GREATER_THAN, 40) | flex |
              reflect(picture_box_),
      }) | flex,

      statusLine(),
  });

  switch (model.overlay) {
  case Overlay::Help:
    return dbox({main, helpOverlay()});
  case Overlay::Marks:
    return dbox({main, marksOverlay()});
  case Overlay::Hashes:
    return dbox({main, hashOverlay()});
  case Overlay::Verify:
    return dbox({main, verifyOverlay()});
  case Overlay::None:
    break;
  }
  return main;
}
