#include "verify.h"
#include "hash.h"

#include <algorithm>
#include <vector>

namespace {

// A CRC-32 over a range read straight from the file, in blocks, so a large
// chunk does not have to be resident.
bool crc_over(const BlockReader &read, size_t begin, size_t end,
              size_t file_size, uint32_t &out) {
  if (end < begin || end > file_size) {
    return false;
  }

  Crc32 crc;
  constexpr size_t kBlock = 1u << 16;
  std::vector<uint8_t> block(kBlock);

  size_t pos = begin;
  while (pos < end) {
    const size_t want = std::min(kBlock, end - pos);
    const size_t got = read(pos, block.data(), want);
    if (got == 0) {
      return false;
    }
    crc.update(block.data(), got);
    pos += got;
  }

  out = crc.value();
  return true;
}

bool read_be32(const BlockReader &read, size_t offset, size_t file_size,
               uint32_t &out) {
  if (offset + 4 > file_size) {
    return false;
  }
  uint8_t raw[4];
  if (read(offset, raw, 4) != 4) {
    return false;
  }
  out = (static_cast<uint32_t>(raw[0]) << 24) |
        (static_cast<uint32_t>(raw[1]) << 16) |
        (static_cast<uint32_t>(raw[2]) << 8) | raw[3];
  return true;
}

bool read_le32(const BlockReader &read, size_t offset, size_t file_size,
               uint32_t &out) {
  if (offset + 4 > file_size) {
    return false;
  }
  uint8_t raw[4];
  if (read(offset, raw, 4) != 4) {
    return false;
  }
  out = (static_cast<uint32_t>(raw[3]) << 24) |
        (static_cast<uint32_t>(raw[2]) << 16) |
        (static_cast<uint32_t>(raw[1]) << 8) | raw[0];
  return true;
}

bool read_le16(const BlockReader &read, size_t offset, size_t file_size,
               uint16_t &out) {
  if (offset + 2 > file_size) {
    return false;
  }
  uint8_t raw[2];
  if (read(offset, raw, 2) != 2) {
    return false;
  }
  out = static_cast<uint16_t>((raw[1] << 8) | raw[0]);
  return true;
}

// PNG: each chunk carries a CRC-32 over its type and data, but not over its
// length field.
void verify_png(const Structure &structure, const BlockReader &read,
                size_t file_size, std::vector<ChecksumCheck> &checks) {
  for (const Field &field : structure.fields) {
    if (field.depth != 0 || field.name.rfind("chunk ", 0) != 0) {
      continue;
    }

    uint32_t length = 0;
    if (!read_be32(read, field.offset, file_size, length)) {
      continue;
    }

    const size_t begin = field.offset + 4;              // The type.
    const size_t end = begin + 4 + length;              // Type plus data.
    const size_t crc_offset = end;

    uint32_t stored = 0, computed = 0;
    if (!read_be32(read, crc_offset, file_size, stored)) {
      continue;
    }
    if (!crc_over(read, begin, end, file_size, computed)) {
      continue;
    }

    ChecksumCheck check;
    check.offset = crc_offset;
    check.covers_begin = begin;
    check.covers_end = end;
    check.name = field.name + " crc";
    check.stored = stored;
    check.computed = computed;
    checks.push_back(std::move(check));
  }
}

// ZIP: the entry CRC covers the uncompressed data, so only a stored entry can
// be checked without inflating it.
void verify_zip(const Structure &structure, const BlockReader &read,
                size_t file_size, std::vector<ChecksumCheck> &checks) {
  for (const Field &field : structure.fields) {
    if (field.depth != 0 || field.name.rfind("entry ", 0) != 0) {
      continue;
    }

    const size_t header = field.offset;
    uint16_t method = 0, name_length = 0, extra_length = 0;
    uint32_t stored = 0, compressed = 0;
    if (!read_le16(read, header + 8, file_size, method) ||
        !read_le32(read, header + 14, file_size, stored) ||
        !read_le32(read, header + 18, file_size, compressed) ||
        !read_le16(read, header + 26, file_size, name_length) ||
        !read_le16(read, header + 28, file_size, extra_length)) {
      continue;
    }
    if (method != 0 || compressed == 0) {
      continue; // Deflated data would have to be inflated first.
    }

    const size_t begin = header + 30 + name_length + extra_length;
    const size_t end = begin + compressed;

    uint32_t computed = 0;
    if (!crc_over(read, begin, end, file_size, computed)) {
      continue;
    }

    ChecksumCheck check;
    check.offset = header + 14;
    check.covers_begin = begin;
    check.covers_end = end;
    check.name = field.name + " crc";
    check.stored = stored;
    check.computed = computed;
    checks.push_back(std::move(check));
  }
}

} // namespace

std::vector<ChecksumCheck> verify_checksums(const Structure &structure,
                                            const BlockReader &read,
                                            size_t file_size) {
  std::vector<ChecksumCheck> checks;
  if (structure.empty() || file_size == 0) {
    return checks;
  }

  if (structure.format == "PNG") {
    verify_png(structure, read, file_size, checks);
  } else if (structure.format == "ZIP") {
    verify_zip(structure, read, file_size, checks);
  }
  return checks;
}

std::string checksum_summary(const std::vector<ChecksumCheck> &checks) {
  if (checks.empty()) {
    return "nothing in this file carries a checksum hextui can recompute";
  }

  size_t bad = 0;
  for (const ChecksumCheck &check : checks) {
    if (!check.ok()) {
      ++bad;
    }
  }

  if (bad == 0) {
    return std::to_string(checks.size()) +
           (checks.size() == 1 ? " checksum ok" : " checksums ok");
  }
  return std::to_string(bad) + " of " + std::to_string(checks.size()) +
         " checksums FAILED";
}
