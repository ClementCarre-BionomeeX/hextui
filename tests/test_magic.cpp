#include "magic.h"
#include "test_harness.h"

#include <string>
#include <vector>

namespace {

std::string identify(const std::string &bytes) {
  return identify_format(
      reinterpret_cast<const unsigned char *>(bytes.data()), bytes.size());
}

} // namespace

TEST(recognises_common_formats) {
  CHECK_EQ(identify(std::string("\x89PNG\r\n\x1a\n", 8)),
           std::string("PNG image"));
  CHECK_EQ(identify(std::string("\xff\xd8\xff\xe0", 4)),
           std::string("JPEG image"));
  CHECK_EQ(identify("GIF89a..."), std::string("GIF image"));
  CHECK_EQ(identify("%PDF-1.7"), std::string("PDF document"));
  CHECK_EQ(identify(std::string("PK\x03\x04....", 8)),
           std::string("ZIP archive"));
  CHECK_EQ(identify(std::string("\x1f\x8b\x08", 3)),
           std::string("gzip stream"));
  CHECK_EQ(identify(std::string("\x28\xb5\x2f\xfd", 4)),
           std::string("Zstandard frame"));
  CHECK_EQ(identify(std::string("\0asm\x01\0\0\0", 8)),
           std::string("WebAssembly module"));
  CHECK_EQ(identify("#!/bin/sh\n"), std::string("script with a shebang"));
}

// The word size and byte order are exactly what you need in order to know how
// to set the inspector, so ELF reports them rather than just saying "ELF".
TEST(elf_reports_width_and_byte_order) {
  std::string elf64le(std::string("\x7f" "ELF", 4));
  elf64le += '\x02'; // 64-bit
  elf64le += '\x01'; // little-endian
  CHECK_EQ(identify(elf64le), std::string("ELF 64-bit little-endian"));

  std::string elf32be(std::string("\x7f" "ELF", 4));
  elf32be += '\x01';
  elf32be += '\x02';
  CHECK_EQ(identify(elf32be), std::string("ELF 32-bit big-endian"));
}

// RIFF is a container; the useful name is in bytes 8..11.
TEST(riff_resolves_its_payload) {
  CHECK_EQ(identify(std::string("RIFF\0\0\0\0WAVE", 12)),
           std::string("WAV audio"));
  CHECK_EQ(identify(std::string("RIFF\0\0\0\0WEBP", 12)),
           std::string("WebP image"));
  CHECK_EQ(identify(std::string("RIFF\0\0\0\0AVI ", 12)),
           std::string("AVI video"));
  // Unknown payload still identifies as the container.
  CHECK_EQ(identify(std::string("RIFF\0\0\0\0ZZZZ", 12)),
           std::string("RIFF container"));
}

TEST(tar_is_found_at_its_offset) {
  std::string tar(257, '\0');
  tar += "ustar";
  CHECK_EQ(identify(tar), std::string("tar archive"));
}

// Saying nothing is better than guessing.
TEST(unknown_input_returns_empty) {
  CHECK_EQ(identify("just some words"), std::string(""));
  CHECK_EQ(identify(""), std::string(""));
  CHECK_EQ(identify_format(nullptr, 0), std::string(""));
}

TEST(truncated_input_does_not_over_read) {
  // A prefix of PNG's signature must not match, and must not read past the end.
  CHECK_EQ(identify(std::string("\x89PNG", 4)), std::string(""));
  CHECK_EQ(identify(std::string("\x7f", 1)), std::string(""));
  CHECK_EQ(identify(std::string("P", 1)), std::string(""));
}
