#include "structure.h"
#include "test_harness.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace {

BlockReader reader_over(const std::vector<uint8_t> &data) {
  return [&data](size_t offset, uint8_t *dst, size_t n) -> size_t {
    if (offset >= data.size()) {
      return 0;
    }
    const size_t want = std::min(n, data.size() - offset);
    std::memcpy(dst, data.data() + offset, want);
    return want;
  };
}

Structure parse(const std::vector<uint8_t> &data) {
  return parse_structure(reader_over(data), data.size());
}

void put_be(std::vector<uint8_t> &out, uint64_t value, size_t width) {
  for (size_t i = 0; i < width; ++i) {
    out.push_back(static_cast<uint8_t>(value >> (8 * (width - 1 - i))));
  }
}

void put_le(std::vector<uint8_t> &out, uint64_t value, size_t width) {
  for (size_t i = 0; i < width; ++i) {
    out.push_back(static_cast<uint8_t>(value >> (8 * i)));
  }
}

void put_le_at(std::vector<uint8_t> &out, size_t offset, uint64_t value,
               size_t width) {
  for (size_t i = 0; i < width; ++i) {
    out[offset + i] = static_cast<uint8_t>(value >> (8 * i));
  }
}

void put_text(std::vector<uint8_t> &out, const std::string &text) {
  out.insert(out.end(), text.begin(), text.end());
}

// A PNG with one IHDR (1x2, 8-bit truecolour+alpha) and an IEND.
std::vector<uint8_t> make_png() {
  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

  put_be(png, 13, 4);
  put_text(png, "IHDR");
  put_be(png, 1, 4);  // width
  put_be(png, 2, 4);  // height
  png.push_back(8);   // bit depth
  png.push_back(6);   // colour type: truecolour+alpha
  png.push_back(0);   // compression
  png.push_back(0);   // filter
  png.push_back(0);   // interlace
  put_be(png, 0xDEADBEEF, 4); // crc, not checked

  put_be(png, 0, 4);
  put_text(png, "IEND");
  put_be(png, 0xAE426082, 4);
  return png;
}

// A 64-bit little-endian ELF with a .text section and a .shstrtab.
std::vector<uint8_t> make_elf() {
  std::vector<uint8_t> elf;

  // e_ident. Written a byte at a time rather than with an initializer list:
  // GCC 12 issues a spurious -Wstringop-overflow for the latter.
  elf.push_back(0x7F);
  elf.push_back('E');
  elf.push_back('L');
  elf.push_back('F');
  elf.push_back(2); // 64-bit
  elf.push_back(1); // little-endian
  elf.push_back(1); // version
  elf.push_back(0); // os abi
  elf.push_back(0); // abi version
  elf.insert(elf.end(), 7, 0);

  put_le(elf, 2, 2);         // e_type: EXEC
  put_le(elf, 0x3E, 2);      // e_machine: x86-64
  put_le(elf, 1, 4);         // e_version
  put_le(elf, 0x401000, 8);  // e_entry
  put_le(elf, 0, 8);         // e_phoff
  put_le(elf, 64, 8);        // e_shoff
  put_le(elf, 0, 4);         // e_flags
  put_le(elf, 64, 2);        // e_ehsize
  put_le(elf, 0, 2);         // e_phentsize
  put_le(elf, 0, 2);         // e_phnum
  put_le(elf, 64, 2);        // e_shentsize
  put_le(elf, 3, 2);         // e_shnum
  put_le(elf, 2, 2);         // e_shstrndx

  const size_t text_offset = 64 + 3 * 64;    // 256
  const size_t names_offset = text_offset + 16; // 272

  // Section 0: the mandatory null entry.
  elf.insert(elf.end(), 64, 0);

  // Section 1: .text
  put_le(elf, 1, 4);            // sh_name -> ".text"
  put_le(elf, 1, 4);            // sh_type: PROGBITS
  put_le(elf, 6, 8);            // sh_flags
  put_le(elf, 0x401000, 8);     // sh_addr
  put_le(elf, text_offset, 8);  // sh_offset
  put_le(elf, 16, 8);           // sh_size
  put_le(elf, 0, 4);            // sh_link
  put_le(elf, 0, 4);            // sh_info
  put_le(elf, 16, 8);           // sh_addralign
  put_le(elf, 0, 8);            // sh_entsize

  // Section 2: .shstrtab
  put_le(elf, 7, 4);            // sh_name -> ".shstrtab"
  put_le(elf, 3, 4);            // sh_type: STRTAB
  put_le(elf, 0, 8);
  put_le(elf, 0, 8);
  put_le(elf, names_offset, 8);
  put_le(elf, 17, 8);
  put_le(elf, 0, 4);
  put_le(elf, 0, 4);
  put_le(elf, 1, 8);
  put_le(elf, 0, 8);

  elf.insert(elf.end(), 16, 0x90); // .text contents

  elf.push_back(0);
  put_text(elf, ".text");
  elf.push_back(0);
  put_text(elf, ".shstrtab");
  elf.push_back(0);
  return elf;
}

std::vector<uint8_t> make_wav() {
  std::vector<uint8_t> wav;
  put_text(wav, "RIFF");
  put_le(wav, 36, 4);
  put_text(wav, "WAVE");

  put_text(wav, "fmt ");
  put_le(wav, 16, 4);
  put_le(wav, 1, 2);     // PCM
  put_le(wav, 2, 2);     // channels
  put_le(wav, 44100, 4); // sample rate
  put_le(wav, 176400, 4);
  put_le(wav, 4, 2);
  put_le(wav, 16, 2); // bits per sample

  put_text(wav, "data");
  put_le(wav, 4, 4);
  wav.insert(wav.end(), 4, 0);
  return wav;
}

const Field *find_field(const Structure &s, const std::string &name) {
  for (const Field &field : s.fields) {
    if (field.name == name) {
      return &field;
    }
  }
  return nullptr;
}

} // namespace

TEST(png_chunks_are_walked) {
  const Structure s = parse(make_png());

  CHECK_EQ(s.format, std::string("PNG"));
  CHECK(find_field(s, "signature") != nullptr);
  CHECK(find_field(s, "chunk IHDR") != nullptr);
  CHECK(find_field(s, "chunk IEND") != nullptr);
  CHECK(s.note.empty());

  const Field *ihdr = find_field(s, "chunk IHDR");
  CHECK_EQ(ihdr->offset, size_t{8});
  CHECK_EQ(ihdr->length, size_t{13 + 12});
}

TEST(png_ihdr_fields_are_decoded) {
  const Structure s = parse(make_png());

  const Field *width = find_field(s, "width");
  const Field *height = find_field(s, "height");
  CHECK(width != nullptr);
  CHECK(height != nullptr);
  CHECK_EQ(width->value, std::string("1"));
  CHECK_EQ(height->value, std::string("2"));
  CHECK_EQ(width->offset, size_t{16}); // 8 signature + 4 length + 4 type

  const Field *colour = find_field(s, "colour type");
  CHECK(colour != nullptr);
  CHECK_EQ(colour->value, std::string("6 (truecolour+alpha)"));
}

TEST(field_at_returns_the_innermost_region) {
  const Structure s = parse(make_png());

  // Offset 16 is inside the IHDR chunk, inside its data, and is the width.
  const Field *field = field_at(s, 16);
  CHECK(field != nullptr);
  CHECK_EQ(field->name, std::string("width"));

  // The path names every level above it.
  const std::string path = field_path(s, 16);
  CHECK(path.find("chunk IHDR") != std::string::npos);
  CHECK(path.find("width") != std::string::npos);

  // Offset 0 is the signature, which has no children.
  const Field *signature = field_at(s, 0);
  CHECK(signature != nullptr);
  CHECK_EQ(signature->name, std::string("signature"));
}

TEST(field_navigation_steps_through_boundaries) {
  const Structure s = parse(make_png());

  size_t target = 0;
  CHECK(next_field_start(s, 0, target));
  CHECK_EQ(target, size_t{8}); // The IHDR chunk starts here.

  CHECK(previous_field_start(s, 8, target));
  CHECK_EQ(target, size_t{0});

  CHECK(!previous_field_start(s, 0, target)); // Nothing before the start.

  // Walking forward terminates rather than sticking on the last field.
  size_t cursor = 0;
  int steps = 0;
  while (next_field_start(s, cursor, cursor) && steps < 1000) {
    ++steps;
  }
  CHECK(steps < 1000);
}

TEST(elf_header_and_sections_are_parsed) {
  const Structure s = parse(make_elf());

  CHECK_EQ(s.format, std::string("ELF64 little-endian"));

  const Field *machine = find_field(s, "machine");
  CHECK(machine != nullptr);
  CHECK_EQ(machine->value, std::string("62 (x86-64)"));

  const Field *type = find_field(s, "type");
  CHECK(type != nullptr);
  CHECK_EQ(type->value, std::string("2 (EXEC executable)"));

  // Sections are named from the string table, not numbered.
  const Field *text = find_field(s, ".text");
  CHECK(text != nullptr);
  CHECK_EQ(text->offset, size_t{256});
  CHECK_EQ(text->length, size_t{16});

  CHECK(find_field(s, ".shstrtab") != nullptr);
  CHECK(find_field(s, "section header table") != nullptr);
}

TEST(elf_fields_come_out_in_offset_order) {
  const Structure s = parse(make_elf());

  // The section headers are listed in table order, which is not file order;
  // the pane relies on the result being sorted.
  for (size_t i = 1; i < s.fields.size(); ++i) {
    CHECK(s.fields[i - 1].offset <= s.fields[i].offset);
  }
}

TEST(riff_chunks_and_wav_format_are_parsed) {
  const Structure s = parse(make_wav());

  CHECK_EQ(s.format, std::string("RIFF (WAVE)"));
  CHECK(find_field(s, "chunk fmt ") != nullptr);
  CHECK(find_field(s, "chunk data") != nullptr);

  const Field *rate = find_field(s, "sample rate");
  CHECK(rate != nullptr);
  CHECK_EQ(rate->value, std::string("44100 Hz"));

  const Field *channels = find_field(s, "channels");
  CHECK(channels != nullptr);
  CHECK_EQ(channels->value, std::string("2"));
}

TEST(gif_blocks_are_walked) {
  std::vector<uint8_t> gif;
  put_text(gif, "GIF89a");
  put_le(gif, 4, 2); // width
  put_le(gif, 3, 2); // height
  gif.push_back(0);  // packed: no global colour table
  gif.push_back(0);
  gif.push_back(0);
  gif.push_back(0x3B); // trailer

  const Structure s = parse(gif);
  CHECK_EQ(s.format, std::string("GIF"));

  const Field *descriptor = find_field(s, "logical screen descriptor");
  CHECK(descriptor != nullptr);
  CHECK_EQ(descriptor->value, std::string("4x3"));
  CHECK(find_field(s, "trailer") != nullptr);
}

TEST(zip_local_headers_are_walked) {
  std::vector<uint8_t> zip;
  const std::string name = "hello.txt";

  put_text(zip, "PK");
  zip.push_back(0x03);
  zip.push_back(0x04);
  put_le(zip, 20, 2); // version needed
  put_le(zip, 0, 2);  // flags
  put_le(zip, 0, 2);  // method: stored
  put_le(zip, 0, 2);  // time
  put_le(zip, 0, 2);  // date
  put_le(zip, 0x12345678, 4);
  put_le(zip, 5, 4);  // compressed size
  put_le(zip, 5, 4);  // uncompressed size
  put_le(zip, name.size(), 2);
  put_le(zip, 0, 2); // extra length
  put_text(zip, name);
  put_text(zip, "world");

  const Structure s = parse(zip);
  CHECK_EQ(s.format, std::string("ZIP"));

  const Field *entry = find_field(s, "entry hello.txt");
  CHECK(entry != nullptr);
  CHECK_EQ(entry->offset, size_t{0});
  CHECK_EQ(entry->length, size_t{30 + 9 + 5});
  CHECK_EQ(entry->value, std::string("stored, 5 -> 5 bytes"));
}

// The parsers follow lengths taken from the file, so the file gets to lie.
TEST(a_length_running_past_the_end_is_refused) {
  std::vector<uint8_t> png = make_png();
  // Claim the IHDR chunk holds 4 GB of data.
  png[8] = 0xFF;
  png[9] = 0xFF;
  png[10] = 0xFF;
  png[11] = 0xFF;

  const Structure s = parse(png);
  CHECK_EQ(s.format, std::string("PNG"));
  CHECK(!s.note.empty()); // Said why it stopped rather than reading on.

  // Only the signature survived; no field claims bytes outside the file.
  for (const Field &field : s.fields) {
    CHECK(field.offset <= png.size());
    CHECK(field.offset + field.length <= png.size());
  }
}

TEST(a_zip_size_running_past_the_end_is_refused) {
  std::vector<uint8_t> zip;
  put_text(zip, "PK");
  zip.push_back(0x03);
  zip.push_back(0x04);
  zip.insert(zip.end(), 26, 0);
  put_le_at(zip, 18, 0xFFFFFFFF, 4); // compressed size
  put_le_at(zip, 26, 0, 2);          // name length

  const Structure s = parse(zip);
  CHECK_EQ(s.format, std::string("ZIP"));
  for (const Field &field : s.fields) {
    CHECK(field.offset + field.length <= zip.size());
  }
}

TEST(truncation_at_every_point_is_survivable) {
  // Each prefix of a valid file is an invalid one. None of them may hang,
  // crash, or produce a field pointing outside the data.
  for (const std::vector<uint8_t> &whole :
       {make_png(), make_elf(), make_wav()}) {
    for (size_t length = 0; length <= whole.size(); ++length) {
      const std::vector<uint8_t> prefix(whole.begin(),
                                        whole.begin() +
                                            static_cast<long>(length));
      const Structure s = parse(prefix);
      for (const Field &field : s.fields) {
        CHECK(field.offset + field.length <= prefix.size());
      }
    }
  }
}

TEST(unrecognised_files_produce_nothing) {
  const std::vector<uint8_t> data(500, 0x5A);
  const Structure s = parse(data);

  CHECK(s.empty());
  CHECK(s.format.empty());
  CHECK(field_at(s, 0) == nullptr);
  CHECK_EQ(field_path(s, 0), std::string(""));

  size_t target = 0;
  CHECK(!next_field_start(s, 0, target));
}

TEST(an_empty_file_parses_to_nothing) {
  const std::vector<uint8_t> empty;
  const Structure s = parse(empty);
  CHECK(s.empty());
}
