#include "structure.h"

#include <algorithm>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace {

// A parser that follows lengths through a file will meet a corrupt one sooner
// or later; these keep a bad length from turning into an unbounded walk.
constexpr size_t kMaxFields = 4000;
constexpr int kMaxIterations = 100000;

std::string hex_string(uint64_t value, int width) {
  std::ostringstream out;
  out << "0x" << std::hex << std::setfill('0') << std::setw(width) << value;
  return out.str();
}

// Bounds-checked reads. Nothing below ever indexes the file directly, so a
// length taken from the file cannot walk off the end of it.
class Walker {
public:
  Walker(const BlockReader &read, size_t size) : read_(read), size_(size) {}

  size_t size() const { return size_; }

  bool has(size_t offset, size_t n) const {
    return offset <= size_ && size_ - offset >= n;
  }

  bool bytes(size_t offset, uint8_t *dst, size_t n) const {
    if (n == 0) {
      return true;
    }
    if (!has(offset, n)) {
      return false;
    }
    return read_(offset, dst, n) == n;
  }

  bool u8(size_t offset, uint8_t &out) const { return bytes(offset, &out, 1); }

  bool be16(size_t offset, uint16_t &out) const {
    uint8_t b[2];
    if (!bytes(offset, b, 2)) {
      return false;
    }
    out = static_cast<uint16_t>((b[0] << 8) | b[1]);
    return true;
  }

  bool le16(size_t offset, uint16_t &out) const {
    uint8_t b[2];
    if (!bytes(offset, b, 2)) {
      return false;
    }
    out = static_cast<uint16_t>((b[1] << 8) | b[0]);
    return true;
  }

  bool be32(size_t offset, uint32_t &out) const {
    uint8_t b[4];
    if (!bytes(offset, b, 4)) {
      return false;
    }
    out = (static_cast<uint32_t>(b[0]) << 24) |
          (static_cast<uint32_t>(b[1]) << 16) |
          (static_cast<uint32_t>(b[2]) << 8) | b[3];
    return true;
  }

  bool le32(size_t offset, uint32_t &out) const {
    uint8_t b[4];
    if (!bytes(offset, b, 4)) {
      return false;
    }
    out = (static_cast<uint32_t>(b[3]) << 24) |
          (static_cast<uint32_t>(b[2]) << 16) |
          (static_cast<uint32_t>(b[1]) << 8) | b[0];
    return true;
  }

  bool word(size_t offset, size_t width, bool big_endian, uint64_t &out) const {
    uint8_t b[8];
    if (width > sizeof(b) || !bytes(offset, b, width)) {
      return false;
    }
    out = 0;
    for (size_t i = 0; i < width; ++i) {
      const uint8_t byte = big_endian ? b[i] : b[width - 1 - i];
      out = (out << 8) | byte;
    }
    return true;
  }

  // A fixed-width tag such as a PNG chunk type or a RIFF form. Unprintable
  // bytes become '?' rather than corrupting the display.
  std::string tag(size_t offset, size_t n) const {
    std::string out;
    for (size_t i = 0; i < n; ++i) {
      uint8_t byte = 0;
      if (!u8(offset + i, byte)) {
        break;
      }
      out += (byte >= 32 && byte <= 126) ? static_cast<char>(byte) : '?';
    }
    return out;
  }

  // A length-prefixed name, used by zip entries.
  std::string text(size_t offset, size_t n) const {
    std::string out;
    for (size_t i = 0; i < n && i < 200; ++i) {
      uint8_t byte = 0;
      if (!u8(offset + i, byte)) {
        break;
      }
      out += (byte >= 32 && byte <= 126) ? static_cast<char>(byte) : '.';
    }
    return out;
  }

  bool starts_with(const void *magic, size_t n) const {
    uint8_t got[16];
    if (n > sizeof(got) || !bytes(0, got, n)) {
      return false;
    }
    return std::memcmp(got, magic, n) == 0;
  }

private:
  const BlockReader &read_;
  size_t size_;
};

// The one place a field is created, and so the one place that has to hold the
// invariant the whole overlay rests on: no field ever names a byte that is not
// in the file. Parsers below emit fields at fixed offsets from a header
// without re-checking the size, and a truncated file makes every one of those
// a lie.
void add(const Walker &w, Structure &s, size_t offset, size_t length, int depth,
         const std::string &name, const std::string &value = "") {
  if (s.fields.size() >= kMaxFields || offset >= w.size()) {
    return;
  }
  Field field;
  field.offset = offset;
  field.length = std::min(length, w.size() - offset);
  field.depth = depth;
  field.name = name;
  field.value = value;
  s.fields.push_back(field);
}

bool full(const Structure &s) { return s.fields.size() >= kMaxFields; }

// --------------------------------------------------------------------------
// PNG
// --------------------------------------------------------------------------

const char *png_colour_type(uint8_t value) {
  switch (value) {
  case 0:
    return "greyscale";
  case 2:
    return "truecolour";
  case 3:
    return "indexed";
  case 4:
    return "greyscale+alpha";
  case 6:
    return "truecolour+alpha";
  default:
    return "unknown";
  }
}

void parse_png_ihdr(const Walker &w, Structure &s, size_t data) {
  uint32_t width = 0, height = 0;
  uint8_t depth = 0, colour = 0, compression = 0, filter = 0, interlace = 0;
  if (!w.be32(data, width) || !w.be32(data + 4, height) ||
      !w.u8(data + 8, depth) || !w.u8(data + 9, colour) ||
      !w.u8(data + 10, compression) || !w.u8(data + 11, filter) ||
      !w.u8(data + 12, interlace)) {
    return;
  }
  add(w, s,data, 4, 2, "width", std::to_string(width));
  add(w, s,data + 4, 4, 2, "height", std::to_string(height));
  add(w, s,data + 8, 1, 2, "bit depth", std::to_string(depth));
  add(w, s,data + 9, 1, 2, "colour type",
      std::to_string(colour) + " (" + png_colour_type(colour) + ")");
  add(w, s,data + 10, 1, 2, "compression", std::to_string(compression));
  add(w, s,data + 11, 1, 2, "filter", std::to_string(filter));
  add(w, s,data + 12, 1, 2, "interlace",
      interlace ? "1 (Adam7)" : "0 (none)");
}

bool parse_png(const Walker &w, Structure &s) {
  static const uint8_t kMagic[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  if (!w.starts_with(kMagic, sizeof(kMagic))) {
    return false;
  }

  s.format = "PNG";
  add(w, s,0, 8, 0, "signature");

  size_t pos = 8;
  for (int guard = 0; guard < kMaxIterations && !full(s); ++guard) {
    uint32_t length = 0;
    if (!w.be32(pos, length)) {
      break;
    }
    const std::string type = w.tag(pos + 4, 4);
    const size_t total = static_cast<size_t>(length) + 12;
    if (!w.has(pos, total)) {
      s.note = "chunk '" + type + "' runs past the end of the file";
      break;
    }

    add(w, s,pos, total, 0, "chunk " + type,
        std::to_string(length) + " bytes of data");
    add(w, s,pos, 4, 1, "length", std::to_string(length));
    add(w, s,pos + 4, 4, 1, "type", type);
    if (length > 0) {
      add(w, s,pos + 8, length, 1, "data");
    }

    if (type == "IHDR" && length >= 13) {
      parse_png_ihdr(w, s, pos + 8);
    }

    uint32_t crc = 0;
    w.be32(pos + 8 + length, crc);
    add(w, s,pos + 8 + length, 4, 1, "crc", hex_string(crc, 8));

    pos += total;
    if (type == "IEND") {
      break;
    }
  }
  return true;
}

// --------------------------------------------------------------------------
// JPEG
// --------------------------------------------------------------------------

const char *jpeg_marker_name(uint8_t marker) {
  switch (marker) {
  case 0xC0:
    return "SOF0 baseline";
  case 0xC1:
    return "SOF1 extended";
  case 0xC2:
    return "SOF2 progressive";
  case 0xC4:
    return "DHT huffman table";
  case 0xC8:
    return "JPG";
  case 0xCC:
    return "DAC arithmetic";
  case 0xD8:
    return "SOI";
  case 0xD9:
    return "EOI";
  case 0xDA:
    return "SOS scan";
  case 0xDB:
    return "DQT quantisation";
  case 0xDD:
    return "DRI restart interval";
  case 0xE0:
    return "APP0 JFIF";
  case 0xE1:
    return "APP1 Exif/XMP";
  case 0xE2:
    return "APP2 ICC";
  case 0xED:
    return "APP13 Photoshop";
  case 0xEE:
    return "APP14 Adobe";
  case 0xFE:
    return "COM comment";
  default:
    break;
  }
  if (marker >= 0xE0 && marker <= 0xEF) {
    return "APPn";
  }
  return "segment";
}

bool jpeg_is_standalone(uint8_t marker) {
  return marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7);
}

void parse_jpeg_sof(const Walker &w, Structure &s, size_t payload) {
  uint8_t precision = 0, components = 0;
  uint16_t height = 0, width = 0;
  if (!w.u8(payload, precision) || !w.be16(payload + 1, height) ||
      !w.be16(payload + 3, width) || !w.u8(payload + 5, components)) {
    return;
  }
  add(w, s,payload, 1, 2, "precision", std::to_string(precision) + " bits");
  add(w, s,payload + 1, 2, 2, "height", std::to_string(height));
  add(w, s,payload + 3, 2, 2, "width", std::to_string(width));
  add(w, s,payload + 5, 1, 2, "components", std::to_string(components));
}

bool parse_jpeg(const Walker &w, Structure &s) {
  static const uint8_t kMagic[2] = {0xFF, 0xD8};
  if (!w.starts_with(kMagic, sizeof(kMagic))) {
    return false;
  }

  s.format = "JPEG";
  add(w, s,0, 2, 0, "SOI", "start of image");

  size_t pos = 2;
  for (int guard = 0; guard < kMaxIterations && !full(s); ++guard) {
    uint8_t lead = 0, marker = 0;
    if (!w.u8(pos, lead) || !w.u8(pos + 1, marker)) {
      break;
    }
    if (lead != 0xFF) {
      s.note = "expected a marker at " + hex_string(pos, 1);
      break;
    }
    // Fill bytes: any number of 0xFF may precede the marker itself.
    size_t marker_pos = pos + 1;
    while (marker == 0xFF && w.u8(marker_pos + 1, marker)) {
      ++marker_pos;
    }

    const std::string name = jpeg_marker_name(marker);

    if (marker == 0xD9) {
      add(w, s,pos, marker_pos + 1 - pos, 0, "EOI", "end of image");
      break;
    }
    if (jpeg_is_standalone(marker)) {
      add(w, s,pos, marker_pos + 1 - pos, 0, name);
      pos = marker_pos + 1;
      continue;
    }

    uint16_t length = 0;
    if (!w.be16(marker_pos + 1, length) || length < 2) {
      s.note = "bad segment length at " + hex_string(pos, 1);
      break;
    }
    const size_t header = marker_pos + 1 - pos; // 0xFF... plus the marker.
    const size_t total = header + length;
    if (!w.has(pos, total)) {
      s.note = "segment runs past the end of the file";
      break;
    }

    add(w, s,pos, total, 0, name, std::to_string(length - 2) + " bytes");
    add(w, s,pos, header, 1, "marker", hex_string(marker, 2));
    add(w, s,marker_pos + 1, 2, 1, "length", std::to_string(length));
    if (length > 2) {
      add(w, s,marker_pos + 3, length - 2, 1, "payload");
      if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
        parse_jpeg_sof(w, s, marker_pos + 3);
      }
    }

    pos += total;
    if (marker == 0xDA) {
      // Everything from here to the next marker is entropy-coded, and finding
      // that boundary means decoding. Naming the region is the honest answer.
      if (pos < w.size()) {
        add(w, s,pos, w.size() - pos, 0, "entropy-coded data");
      }
      s.note = "scan data is not parsed";
      break;
    }
  }
  return true;
}

// --------------------------------------------------------------------------
// GIF
// --------------------------------------------------------------------------

// Walks a chain of length-prefixed sub-blocks to its terminator.
bool gif_skip_subblocks(const Walker &w, size_t pos, size_t &end) {
  size_t p = pos;
  for (int guard = 0; guard < kMaxIterations; ++guard) {
    uint8_t length = 0;
    if (!w.u8(p, length)) {
      return false;
    }
    ++p;
    if (length == 0) {
      end = p;
      return true;
    }
    if (!w.has(p, length)) {
      return false;
    }
    p += length;
  }
  return false;
}

size_t gif_colour_table_size(uint8_t packed) {
  return (packed & 0x80) ? 3u * (1u << ((packed & 0x07) + 1)) : 0u;
}

bool parse_gif(const Walker &w, Structure &s) {
  const std::string header = w.tag(0, 6);
  if (header != "GIF87a" && header != "GIF89a") {
    return false;
  }

  s.format = "GIF";
  add(w, s,0, 6, 0, "header", header);

  uint16_t width = 0, height = 0;
  uint8_t packed = 0, background = 0, aspect = 0;
  if (!w.le16(6, width) || !w.le16(8, height) || !w.u8(10, packed) ||
      !w.u8(11, background) || !w.u8(12, aspect)) {
    s.note = "truncated screen descriptor";
    return true;
  }

  add(w, s,6, 7, 0, "logical screen descriptor",
      std::to_string(width) + "x" + std::to_string(height));
  add(w, s,6, 2, 1, "width", std::to_string(width));
  add(w, s,8, 2, 1, "height", std::to_string(height));
  add(w, s,10, 1, 1, "packed",
      std::to_string((packed & 0x07) + 1) + " bits per pixel");
  add(w, s,11, 1, 1, "background index", std::to_string(background));
  add(w, s,12, 1, 1, "pixel aspect ratio", std::to_string(aspect));

  size_t pos = 13;
  const size_t global_table = gif_colour_table_size(packed);
  if (global_table > 0) {
    if (!w.has(pos, global_table)) {
      s.note = "truncated global colour table";
      return true;
    }
    add(w, s,pos, global_table, 0, "global colour table",
        std::to_string(global_table / 3) + " entries");
    pos += global_table;
  }

  for (int guard = 0; guard < kMaxIterations && !full(s); ++guard) {
    uint8_t introducer = 0;
    if (!w.u8(pos, introducer)) {
      break;
    }

    if (introducer == 0x3B) {
      add(w, s,pos, 1, 0, "trailer");
      break;
    }

    if (introducer == 0x21) { // Extension block.
      uint8_t label = 0;
      if (!w.u8(pos + 1, label)) {
        break;
      }
      size_t end = 0;
      if (!gif_skip_subblocks(w, pos + 2, end)) {
        s.note = "truncated extension block";
        break;
      }
      const char *name = "extension";
      if (label == 0xF9) {
        name = "graphic control extension";
      } else if (label == 0xFE) {
        name = "comment extension";
      } else if (label == 0x01) {
        name = "plain text extension";
      } else if (label == 0xFF) {
        name = "application extension";
      }
      add(w, s,pos, end - pos, 0, name, hex_string(label, 2));
      pos = end;
      continue;
    }

    if (introducer == 0x2C) { // Image descriptor.
      uint16_t left = 0, top = 0, image_width = 0, image_height = 0;
      uint8_t image_packed = 0;
      if (!w.le16(pos + 1, left) || !w.le16(pos + 3, top) ||
          !w.le16(pos + 5, image_width) || !w.le16(pos + 7, image_height) ||
          !w.u8(pos + 9, image_packed)) {
        break;
      }

      size_t cursor = pos + 10;
      const size_t local_table = gif_colour_table_size(image_packed);
      if (!w.has(cursor, local_table)) {
        s.note = "truncated local colour table";
        break;
      }
      cursor += local_table;

      uint8_t min_code_size = 0;
      if (!w.u8(cursor, min_code_size)) {
        break;
      }
      size_t end = 0;
      if (!gif_skip_subblocks(w, cursor + 1, end)) {
        s.note = "truncated image data";
        break;
      }

      add(w, s,pos, end - pos, 0, "image",
          std::to_string(image_width) + "x" + std::to_string(image_height) +
              " at " + std::to_string(left) + "," + std::to_string(top));
      add(w, s,pos, 10, 1, "image descriptor");
      if (local_table > 0) {
        add(w, s,pos + 10, local_table, 1, "local colour table",
            std::to_string(local_table / 3) + " entries");
      }
      add(w, s,cursor, 1, 1, "lzw minimum code size",
          std::to_string(min_code_size));
      add(w, s,cursor + 1, end - cursor - 1, 1, "image data");
      pos = end;
      continue;
    }

    s.note = "unknown block " + hex_string(introducer, 2) + " at " +
             hex_string(pos, 1);
    break;
  }
  return true;
}

// --------------------------------------------------------------------------
// BMP
// --------------------------------------------------------------------------

bool parse_bmp(const Walker &w, Structure &s) {
  if (w.tag(0, 2) != "BM") {
    return false;
  }

  s.format = "BMP";

  uint32_t file_size = 0, pixel_offset = 0;
  if (!w.le32(2, file_size) || !w.le32(10, pixel_offset)) {
    s.note = "truncated file header";
    return true;
  }

  add(w, s,0, 14, 0, "file header");
  add(w, s,0, 2, 1, "signature", "BM");
  add(w, s,2, 4, 1, "file size", std::to_string(file_size));
  add(w, s,6, 4, 1, "reserved");
  add(w, s,10, 4, 1, "pixel data offset", hex_string(pixel_offset, 1));

  uint32_t header_size = 0;
  if (!w.le32(14, header_size) || !w.has(14, header_size)) {
    s.note = "truncated DIB header";
    return true;
  }

  const char *header_name = "DIB header";
  if (header_size == 12) {
    header_name = "BITMAPCOREHEADER";
  } else if (header_size == 40) {
    header_name = "BITMAPINFOHEADER";
  } else if (header_size == 108) {
    header_name = "BITMAPV4HEADER";
  } else if (header_size == 124) {
    header_name = "BITMAPV5HEADER";
  }
  add(w, s,14, header_size, 0, header_name, std::to_string(header_size) + " bytes");
  add(w, s,14, 4, 1, "header size", std::to_string(header_size));

  if (header_size >= 40) {
    uint32_t width = 0, height = 0, compression = 0;
    uint16_t planes = 0, bits = 0;
    if (w.le32(18, width) && w.le32(22, height) && w.le16(26, planes) &&
        w.le16(28, bits) && w.le32(30, compression)) {
      add(w, s,18, 4, 1, "width", std::to_string(static_cast<int32_t>(width)));
      add(w, s,22, 4, 1, "height", std::to_string(static_cast<int32_t>(height)));
      add(w, s,26, 2, 1, "planes", std::to_string(planes));
      add(w, s,28, 2, 1, "bits per pixel", std::to_string(bits));
      add(w, s,30, 4, 1, "compression", std::to_string(compression));
    }
  }

  if (pixel_offset > 0 && pixel_offset < w.size()) {
    add(w, s,pixel_offset, w.size() - pixel_offset, 0, "pixel data");
  }
  return true;
}

// --------------------------------------------------------------------------
// RIFF (WAV, AVI, WebP)
// --------------------------------------------------------------------------

void parse_riff_fmt(const Walker &w, Structure &s, size_t data) {
  uint16_t format = 0, channels = 0, align = 0, bits = 0;
  uint32_t rate = 0, byte_rate = 0;
  if (!w.le16(data, format) || !w.le16(data + 2, channels) ||
      !w.le32(data + 4, rate) || !w.le32(data + 8, byte_rate) ||
      !w.le16(data + 12, align) || !w.le16(data + 14, bits)) {
    return;
  }
  add(w, s,data, 2, 2, "audio format",
      std::to_string(format) + (format == 1 ? " (PCM)" : ""));
  add(w, s,data + 2, 2, 2, "channels", std::to_string(channels));
  add(w, s,data + 4, 4, 2, "sample rate", std::to_string(rate) + " Hz");
  add(w, s,data + 8, 4, 2, "byte rate", std::to_string(byte_rate));
  add(w, s,data + 12, 2, 2, "block align", std::to_string(align));
  add(w, s,data + 14, 2, 2, "bits per sample", std::to_string(bits));
}

bool parse_riff(const Walker &w, Structure &s) {
  if (w.tag(0, 4) != "RIFF") {
    return false;
  }

  uint32_t riff_size = 0;
  if (!w.le32(4, riff_size)) {
    return false;
  }
  const std::string form = w.tag(8, 4);

  s.format = "RIFF (" + form + ")";
  add(w, s,0, 12, 0, "RIFF header", form);
  add(w, s,0, 4, 1, "signature", "RIFF");
  add(w, s,4, 4, 1, "size", std::to_string(riff_size));
  add(w, s,8, 4, 1, "form type", form);

  size_t pos = 12;
  for (int guard = 0; guard < kMaxIterations && !full(s); ++guard) {
    if (!w.has(pos, 8)) {
      break;
    }
    const std::string id = w.tag(pos, 4);
    uint32_t length = 0;
    if (!w.le32(pos + 4, length)) {
      break;
    }

    // Chunks are padded to an even length, and the pad byte is not counted in
    // the size field.
    const size_t padded = length + (length % 2);
    const size_t total = 8 + padded;
    if (!w.has(pos, 8 + length)) {
      s.note = "chunk '" + id + "' runs past the end of the file";
      break;
    }

    add(w, s,pos, std::min(total, w.size() - pos), 0, "chunk " + id,
        std::to_string(length) + " bytes");
    add(w, s,pos, 4, 1, "id", id);
    add(w, s,pos + 4, 4, 1, "size", std::to_string(length));
    if (length > 0) {
      add(w, s,pos + 8, length, 1, "data");
      if (id == "fmt " && length >= 16) {
        parse_riff_fmt(w, s, pos + 8);
      }
    }

    pos += total;
  }
  return true;
}

// --------------------------------------------------------------------------
// ELF
// --------------------------------------------------------------------------

const char *elf_type_name(uint64_t value) {
  switch (value) {
  case 1:
    return "REL relocatable";
  case 2:
    return "EXEC executable";
  case 3:
    return "DYN shared object";
  case 4:
    return "CORE dump";
  default:
    return "unknown";
  }
}

const char *elf_machine_name(uint64_t value) {
  switch (value) {
  case 0x03:
    return "x86";
  case 0x08:
    return "MIPS";
  case 0x14:
    return "PowerPC";
  case 0x15:
    return "PowerPC64";
  case 0x28:
    return "ARM";
  case 0x2A:
    return "SuperH";
  case 0x3E:
    return "x86-64";
  case 0xB7:
    return "AArch64";
  case 0xF3:
    return "RISC-V";
  default:
    return "unknown";
  }
}

const char *elf_section_type(uint64_t value) {
  switch (value) {
  case 0:
    return "NULL";
  case 1:
    return "PROGBITS";
  case 2:
    return "SYMTAB";
  case 3:
    return "STRTAB";
  case 4:
    return "RELA";
  case 5:
    return "HASH";
  case 6:
    return "DYNAMIC";
  case 7:
    return "NOTE";
  case 8:
    return "NOBITS";
  case 9:
    return "REL";
  case 11:
    return "DYNSYM";
  default:
    return "other";
  }
}

bool parse_elf(const Walker &w, Structure &s) {
  static const uint8_t kMagic[4] = {0x7F, 'E', 'L', 'F'};
  if (!w.starts_with(kMagic, sizeof(kMagic))) {
    return false;
  }

  uint8_t elf_class = 0, encoding = 0, version = 0, osabi = 0;
  if (!w.u8(4, elf_class) || !w.u8(5, encoding) || !w.u8(6, version) ||
      !w.u8(7, osabi)) {
    return false;
  }

  const bool is64 = (elf_class == 2);
  const bool big_endian = (encoding == 2);
  const size_t addr = is64 ? 8 : 4;

  s.format = std::string("ELF") + (is64 ? "64" : "32") + " " +
             (big_endian ? "big-endian" : "little-endian");

  const size_t header_size = is64 ? 64 : 52;
  add(w, s,0, header_size, 0, "ELF header");
  add(w, s,0, 4, 1, "magic", "\\x7fELF");
  add(w, s,4, 1, 1, "class", is64 ? "64-bit" : "32-bit");
  add(w, s,5, 1, 1, "data", big_endian ? "big-endian" : "little-endian");
  add(w, s,6, 1, 1, "version", std::to_string(version));
  add(w, s,7, 1, 1, "os abi", std::to_string(osabi));
  add(w, s,8, 1, 1, "abi version");
  add(w, s,9, 7, 1, "padding");

  uint64_t type = 0, machine = 0, entry = 0, phoff = 0, shoff = 0;
  uint64_t phentsize = 0, phnum = 0, shentsize = 0, shnum = 0, shstrndx = 0;
  const size_t after_ident = 16;
  if (!w.word(after_ident, 2, big_endian, type) ||
      !w.word(after_ident + 2, 2, big_endian, machine) ||
      !w.word(after_ident + 8, addr, big_endian, entry) ||
      !w.word(after_ident + 8 + addr, addr, big_endian, phoff) ||
      !w.word(after_ident + 8 + 2 * addr, addr, big_endian, shoff)) {
    s.note = "truncated ELF header";
    return true;
  }

  const size_t after_shoff = after_ident + 8 + 3 * addr;
  w.word(after_shoff + 6, 2, big_endian, phentsize);
  w.word(after_shoff + 8, 2, big_endian, phnum);
  w.word(after_shoff + 10, 2, big_endian, shentsize);
  w.word(after_shoff + 12, 2, big_endian, shnum);
  w.word(after_shoff + 14, 2, big_endian, shstrndx);

  add(w, s,after_ident, 2, 1, "type",
      std::to_string(type) + " (" + elf_type_name(type) + ")");
  add(w, s,after_ident + 2, 2, 1, "machine",
      std::to_string(machine) + " (" + elf_machine_name(machine) + ")");
  add(w, s,after_ident + 4, 4, 1, "version");
  add(w, s,after_ident + 8, addr, 1, "entry point", hex_string(entry, 1));
  add(w, s,after_ident + 8 + addr, addr, 1, "program header offset",
      hex_string(phoff, 1));
  add(w, s,after_ident + 8 + 2 * addr, addr, 1, "section header offset",
      hex_string(shoff, 1));
  add(w, s,after_shoff + 8, 2, 1, "program header count",
      std::to_string(phnum));
  add(w, s,after_shoff + 12, 2, 1, "section header count",
      std::to_string(shnum));

  if (phoff > 0 && phentsize > 0 && phnum > 0 &&
      w.has(phoff, phentsize * phnum)) {
    add(w, s,phoff, phentsize * phnum, 0, "program header table",
        std::to_string(phnum) + " entries");
  }
  if (shoff == 0 || shentsize == 0 || shnum == 0 ||
      !w.has(shoff, shentsize * shnum)) {
    return true;
  }
  add(w, s,shoff, shentsize * shnum, 0, "section header table",
      std::to_string(shnum) + " entries");

  // Section names live in the section whose index is shstrndx. Without it the
  // sections can still be located, just not named.
  std::vector<uint8_t> names;
  if (shstrndx < shnum) {
    const size_t entry_off = shoff + shstrndx * shentsize;
    // In a section header, sh_offset follows name, type, flags and addr:
    // 4 + 4 + addr + addr bytes in.
    const size_t str_offset_field = entry_off + 8 + 2 * addr;
    uint64_t str_offset = 0, str_size = 0;
    if (w.word(str_offset_field, addr, big_endian, str_offset) &&
        w.word(str_offset_field + addr, addr, big_endian, str_size)) {
      const size_t capped = static_cast<size_t>(std::min<uint64_t>(str_size, 1u << 20));
      if (capped > 0 && w.has(str_offset, capped)) {
        names.resize(capped);
        w.bytes(str_offset, names.data(), capped);
      }
    }
  }

  for (uint64_t i = 0; i < shnum && !full(s); ++i) {
    const size_t entry_off = shoff + static_cast<size_t>(i * shentsize);
    uint64_t name_index = 0, section_type = 0, section_offset = 0,
             section_size = 0;
    if (!w.word(entry_off, 4, big_endian, name_index) ||
        !w.word(entry_off + 4, 4, big_endian, section_type)) {
      break;
    }
    const size_t offset_field = entry_off + 8 + 2 * addr;
    if (!w.word(offset_field, addr, big_endian, section_offset) ||
        !w.word(offset_field + addr, addr, big_endian, section_size)) {
      break;
    }

    std::string name;
    if (name_index < names.size()) {
      for (size_t k = static_cast<size_t>(name_index);
           k < names.size() && names[k] != 0 && name.size() < 64; ++k) {
        name += static_cast<char>(names[k]);
      }
    }
    if (name.empty()) {
      name = "section " + std::to_string(i);
    }

    // NOBITS sections (.bss and friends) occupy no space in the file, so
    // drawing a region for them would be a lie.
    if (section_type == 8 || section_size == 0 ||
        !w.has(section_offset, section_size)) {
      continue;
    }
    add(w, s,static_cast<size_t>(section_offset),
        static_cast<size_t>(section_size), 0, name,
        std::string(elf_section_type(section_type)) + ", " +
            std::to_string(section_size) + " bytes");
  }

  // Sections are listed in header order, which is not always file order.
  std::stable_sort(s.fields.begin(), s.fields.end(),
                   [](const Field &a, const Field &b) {
                     if (a.offset != b.offset) {
                       return a.offset < b.offset;
                     }
                     return a.depth < b.depth;
                   });
  return true;
}

// --------------------------------------------------------------------------
// ZIP
// --------------------------------------------------------------------------

const char *zip_method_name(uint16_t method) {
  switch (method) {
  case 0:
    return "stored";
  case 8:
    return "deflate";
  case 12:
    return "bzip2";
  case 14:
    return "lzma";
  case 93:
    return "zstd";
  default:
    return "method";
  }
}

bool parse_zip(const Walker &w, Structure &s) {
  static const uint8_t kMagic[4] = {'P', 'K', 0x03, 0x04};
  if (!w.starts_with(kMagic, sizeof(kMagic))) {
    return false;
  }

  s.format = "ZIP";

  size_t pos = 0;
  for (int guard = 0; guard < kMaxIterations && !full(s); ++guard) {
    const std::string signature = w.tag(pos, 2);
    uint8_t third = 0, fourth = 0;
    if (signature != "PK" || !w.u8(pos + 2, third) || !w.u8(pos + 3, fourth)) {
      break;
    }

    if (third == 0x03 && fourth == 0x04) { // Local file header.
      uint16_t flags = 0, method = 0, name_length = 0, extra_length = 0;
      uint32_t crc = 0, compressed = 0, uncompressed = 0;
      if (!w.le16(pos + 6, flags) || !w.le16(pos + 8, method) ||
          !w.le32(pos + 14, crc) || !w.le32(pos + 18, compressed) ||
          !w.le32(pos + 22, uncompressed) || !w.le16(pos + 26, name_length) ||
          !w.le16(pos + 28, extra_length)) {
        break;
      }

      const std::string name = w.text(pos + 30, name_length);
      const size_t header = 30 + static_cast<size_t>(name_length) +
                            static_cast<size_t>(extra_length);
      const size_t total = header + compressed;
      if (!w.has(pos, total)) {
        s.note = "entry '" + name + "' runs past the end of the file";
        break;
      }

      add(w, s,pos, total, 0, "entry " + name,
          std::string(zip_method_name(method)) + ", " +
              std::to_string(compressed) + " -> " +
              std::to_string(uncompressed) + " bytes");
      add(w, s,pos, 4, 1, "signature", "PK\\x03\\x04");
      add(w, s,pos + 8, 2, 1, "method",
          std::to_string(method) + " (" + zip_method_name(method) + ")");
      add(w, s,pos + 14, 4, 1, "crc32", hex_string(crc, 8));
      add(w, s,pos + 18, 4, 1, "compressed size", std::to_string(compressed));
      add(w, s,pos + 22, 4, 1, "uncompressed size",
          std::to_string(uncompressed));
      add(w, s,pos + 30, name_length, 1, "name", name);
      if (extra_length > 0) {
        add(w, s,pos + 30 + name_length, extra_length, 1, "extra");
      }
      if (compressed > 0) {
        add(w, s,pos + header, compressed, 1, "compressed data");
      }

      // Bit 3 says the sizes were not known when the header was written; they
      // follow the data instead, so the walk cannot find the next header.
      if ((flags & 0x08) != 0 && compressed == 0) {
        s.note = "entry uses a trailing data descriptor; sizes are not in the "
                 "header, so the walk stops here";
        break;
      }
      pos += total;
      continue;
    }

    if (third == 0x01 && fourth == 0x02) { // Central directory entry.
      uint16_t name_length = 0, extra_length = 0, comment_length = 0;
      if (!w.le16(pos + 28, name_length) || !w.le16(pos + 30, extra_length) ||
          !w.le16(pos + 32, comment_length)) {
        break;
      }
      const std::string name = w.text(pos + 46, name_length);
      const size_t total = 46 + static_cast<size_t>(name_length) +
                           extra_length + comment_length;
      if (!w.has(pos, total)) {
        break;
      }
      add(w, s,pos, total, 0, "central directory: " + name);
      add(w, s,pos + 46, name_length, 1, "name", name);
      pos += total;
      continue;
    }

    if (third == 0x05 && fourth == 0x06) { // End of central directory.
      uint16_t entries = 0, comment_length = 0;
      w.le16(pos + 10, entries);
      w.le16(pos + 20, comment_length);
      add(w, s,pos, 22 + static_cast<size_t>(comment_length), 0,
          "end of central directory", std::to_string(entries) + " entries");
      break;
    }

    s.note = "unknown PK signature at " + hex_string(pos, 1);
    break;
  }
  return true;
}

} // namespace

Structure parse_structure(const BlockReader &read, size_t file_size) {
  Structure structure;
  if (file_size == 0) {
    return structure;
  }

  const Walker walker(read, file_size);

  // Ordered by how distinctive the signature is; each returns false and leaves
  // the structure untouched when its magic does not match.
  if (parse_png(walker, structure)) {
    return structure;
  }
  if (parse_jpeg(walker, structure)) {
    return structure;
  }
  if (parse_gif(walker, structure)) {
    return structure;
  }
  if (parse_elf(walker, structure)) {
    return structure;
  }
  if (parse_zip(walker, structure)) {
    return structure;
  }
  if (parse_riff(walker, structure)) {
    return structure;
  }
  if (parse_bmp(walker, structure)) {
    return structure;
  }
  return structure;
}

const Field *field_at(const Structure &structure, size_t offset) {
  const Field *best = nullptr;
  for (const Field &field : structure.fields) {
    if (field.length == 0) {
      continue;
    }
    if (offset < field.offset || offset >= field.offset + field.length) {
      continue;
    }
    // Later and deeper wins: children are emitted after their parent, so the
    // last match is the innermost region covering the offset.
    if (best == nullptr || field.depth >= best->depth) {
      best = &field;
    }
  }
  return best;
}

std::string field_path(const Structure &structure, size_t offset) {
  std::vector<const Field *> chain;
  for (const Field &field : structure.fields) {
    if (field.length == 0) {
      continue;
    }
    if (offset < field.offset || offset >= field.offset + field.length) {
      continue;
    }
    // Keep one field per depth, the last one seen, which is the containing
    // region at that level.
    while (!chain.empty() && chain.back()->depth >= field.depth) {
      chain.pop_back();
    }
    chain.push_back(&field);
  }

  std::string path;
  for (const Field *field : chain) {
    if (!path.empty()) {
      path += " > ";
    }
    path += field->name;
  }
  return path;
}

bool next_field_start(const Structure &structure, size_t offset, size_t &out) {
  bool found = false;
  size_t best = 0;
  for (const Field &field : structure.fields) {
    if (field.offset > offset && (!found || field.offset < best)) {
      best = field.offset;
      found = true;
    }
  }
  if (found) {
    out = best;
  }
  return found;
}

bool previous_field_start(const Structure &structure, size_t offset,
                          size_t &out) {
  bool found = false;
  size_t best = 0;
  for (const Field &field : structure.fields) {
    if (field.offset < offset && (!found || field.offset > best)) {
      best = field.offset;
      found = true;
    }
  }
  if (found) {
    out = best;
  }
  return found;
}
