#include "magic.h"

#include <cstring>

namespace {

struct Signature {
  size_t offset;
  const char *bytes;
  size_t length;
  const char *name;
};

// Order matters only where one signature is a prefix of another; the more
// specific entry comes first.
const Signature kSignatures[] = {
    {0, "\x89PNG\r\n\x1a\n", 8, "PNG image"},
    {0, "\xff\xd8\xff", 3, "JPEG image"},
    {0, "GIF87a", 6, "GIF image"},
    {0, "GIF89a", 6, "GIF image"},
    {0, "BM", 2, "BMP image"},
    {0, "II*\0", 4, "TIFF image (little-endian)"},
    {0, "MM\0*", 4, "TIFF image (big-endian)"},
    {0, "\0\0\x01\0", 4, "Windows icon"},
    {0, "RIFF", 4, "RIFF container"},
    {0, "OggS", 4, "Ogg container"},
    {0, "fLaC", 4, "FLAC audio"},
    {0, "ID3", 3, "MP3 audio (ID3)"},
    {0, "\x1a\x45\xdf\xa3", 4, "Matroska / WebM"},
    {0, "%PDF-", 5, "PDF document"},
    {0, "{\\rtf", 5, "RTF document"},
    {0, "PK\x03\x04", 4, "ZIP archive"},
    {0, "PK\x05\x06", 4, "ZIP archive (empty)"},
    {0, "PK\x07\x08", 4, "ZIP archive (spanned)"},
    {0, "\x1f\x8b", 2, "gzip stream"},
    {0, "BZh", 3, "bzip2 archive"},
    {0, "\xfd""7zXZ\0", 6, "xz stream"},
    {0, "\x28\xb5\x2f\xfd", 4, "Zstandard frame"},
    {0, "\x04\x22\x4d\x18", 4, "LZ4 frame"},
    {0, "7z\xbc\xaf\x27\x1c", 6, "7-Zip archive"},
    {0, "Rar!\x1a\x07", 6, "RAR archive"},
    {0, "!<arch>", 7, "ar archive (.deb, .a)"},
    {257, "ustar", 5, "tar archive"},
    {0, "\xca\xfe\xba\xbe", 4, "Java class or Mach-O fat binary"},
    {0, "\xfe\xed\xfa\xce", 4, "Mach-O executable (32-bit)"},
    {0, "\xfe\xed\xfa\xcf", 4, "Mach-O executable (64-bit)"},
    {0, "\xcf\xfa\xed\xfe", 4, "Mach-O executable (64-bit, LE)"},
    {0, "MZ", 2, "DOS/Windows executable (PE)"},
    {0, "\0asm", 4, "WebAssembly module"},
    {0, "SQLite format 3\0", 16, "SQLite database"},
    {0, "\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1", 8, "MS Office (OLE2)"},
    {0, "<?xml", 5, "XML document"},
    {0, "#!", 2, "script with a shebang"},
    {0, "\xef\xbb\xbf", 3, "UTF-8 text (BOM)"},
    {0, "\xff\xfe", 2, "UTF-16 text (little-endian BOM)"},
    {0, "\xfe\xff", 2, "UTF-16 text (big-endian BOM)"},
};

bool matches(const unsigned char *data, size_t size, const Signature &sig) {
  if (size < sig.offset + sig.length) {
    return false;
  }
  return std::memcmp(data + sig.offset, sig.bytes, sig.length) == 0;
}

// ELF carries its word size and byte order in the header, which is worth
// reporting: it tells you which way to set the inspector.
std::string describe_elf(const unsigned char *data, size_t size) {
  if (size < 6) {
    return "ELF object";
  }
  const std::string width = (data[4] == 2) ? "64-bit" : "32-bit";
  const std::string order = (data[5] == 2) ? "big-endian" : "little-endian";
  return "ELF " + width + " " + order;
}

} // namespace

std::string identify_format(const unsigned char *data, size_t size) {
  if (data == nullptr || size == 0) {
    return "";
  }

  if (size >= 4 && std::memcmp(data, "\x7f" "ELF", 4) == 0) {
    return describe_elf(data, size);
  }

  for (const Signature &sig : kSignatures) {
    if (matches(data, size, sig)) {
      // RIFF names its payload in bytes 8..11.
      if (std::strcmp(sig.name, "RIFF container") == 0 && size >= 12) {
        if (std::memcmp(data + 8, "WAVE", 4) == 0)
          return "WAV audio";
        if (std::memcmp(data + 8, "AVI ", 4) == 0)
          return "AVI video";
        if (std::memcmp(data + 8, "WEBP", 4) == 0)
          return "WebP image";
      }
      return sig.name;
    }
  }
  return "";
}
