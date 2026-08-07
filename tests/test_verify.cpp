#include "structure.h"
#include "test_harness.h"
#include "verify.h"

#include <algorithm>
#include <cstring>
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

void put_be(std::vector<uint8_t> &out, uint64_t value, size_t width) {
  for (size_t i = 0; i < width; ++i) {
    out.push_back(static_cast<uint8_t>(value >> (8 * (width - 1 - i))));
  }
}

void put_text(std::vector<uint8_t> &out, const std::string &text) {
  out.insert(out.end(), text.begin(), text.end());
}

// A PNG whose CRCs are the real ones. They were computed with zlib, not with
// hextui's own CRC-32, so this is a check and not a tautology.
std::vector<uint8_t> make_png(bool corrupt) {
  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

  put_be(png, 13, 4);
  put_text(png, "IHDR");
  put_be(png, 1, 4); // width
  put_be(png, 2, 4); // height
  png.push_back(8);  // bit depth
  png.push_back(6);  // colour type
  png.push_back(0);
  png.push_back(0);
  png.push_back(0);
  if (corrupt) {
    png[png.size() - 5] = 4; // Change the bit depth, leaving the CRC stale.
  }
  put_be(png, 0x9981b627, 4);

  put_be(png, 0, 4);
  put_text(png, "IEND");
  put_be(png, 0xae426082, 4);
  return png;
}

std::vector<ChecksumCheck> checks_for(const std::vector<uint8_t> &data) {
  const Structure structure =
      parse_structure(reader_over(data), data.size());
  return verify_checksums(structure, reader_over(data), data.size());
}

} // namespace

TEST(png_checksums_are_recomputed_and_agree) {
  const std::vector<uint8_t> png = make_png(/*corrupt=*/false);
  const std::vector<ChecksumCheck> checks = checks_for(png);

  CHECK_EQ(checks.size(), size_t{2});
  for (const ChecksumCheck &check : checks) {
    CHECK(check.ok());
    CHECK_EQ(check.stored, check.computed);
  }
  CHECK(checksum_summary(checks).find("ok") != std::string::npos);
}

TEST(png_checksums_catch_a_changed_byte) {
  const std::vector<uint8_t> png = make_png(/*corrupt=*/true);
  const std::vector<ChecksumCheck> checks = checks_for(png);

  CHECK_EQ(checks.size(), size_t{2});
  // Only the chunk that was touched fails; the other still agrees.
  size_t failures = 0;
  for (const ChecksumCheck &check : checks) {
    if (!check.ok()) {
      ++failures;
      CHECK(check.name.find("IHDR") != std::string::npos);
    }
  }
  CHECK_EQ(failures, size_t{1});
  CHECK(checksum_summary(checks).find("FAILED") != std::string::npos);
}

TEST(a_png_crc_covers_the_type_and_data_but_not_the_length) {
  const std::vector<uint8_t> png = make_png(false);
  const std::vector<ChecksumCheck> checks = checks_for(png);

  // The IHDR chunk starts at 8: length 8..11, type 12..15, data 16..28.
  const ChecksumCheck &ihdr = checks[0];
  CHECK_EQ(ihdr.covers_begin, size_t{12});
  CHECK_EQ(ihdr.covers_end, size_t{29});
  CHECK_EQ(ihdr.offset, size_t{29}); // The stored CRC follows the data.
}

TEST(zip_stored_entries_are_checked) {
  std::vector<uint8_t> zip;
  const std::string name = "a.txt";
  const std::string body = "hello";

  // CRC-32 of "hello", from zlib.
  const uint32_t crc = 0x3610a686;

  put_text(zip, "PK");
  zip.push_back(0x03);
  zip.push_back(0x04);
  for (int i = 0; i < 2; ++i) zip.push_back(0); // version
  for (int i = 0; i < 2; ++i) zip.push_back(0); // flags
  for (int i = 0; i < 2; ++i) zip.push_back(0); // method 0 = stored
  for (int i = 0; i < 4; ++i) zip.push_back(0); // time, date
  for (int i = 0; i < 4; ++i) {
    zip.push_back(static_cast<uint8_t>(crc >> (8 * i)));
  }
  for (int i = 0; i < 4; ++i) {
    zip.push_back(static_cast<uint8_t>(body.size() >> (8 * i)));
  }
  for (int i = 0; i < 4; ++i) {
    zip.push_back(static_cast<uint8_t>(body.size() >> (8 * i)));
  }
  zip.push_back(static_cast<uint8_t>(name.size()));
  zip.push_back(0);
  zip.push_back(0); // extra length
  zip.push_back(0);
  put_text(zip, name);
  put_text(zip, body);

  const std::vector<ChecksumCheck> checks = checks_for(zip);
  CHECK_EQ(checks.size(), size_t{1});
  CHECK(checks[0].ok());
  CHECK_EQ(checks[0].computed, crc);
}

TEST(nothing_is_claimed_for_a_format_without_checksums) {
  // A BMP declares no CRC, so there is nothing to verify and nothing to fake.
  // Sized up front rather than grown: GCC 12 raises a spurious
  // -Warray-bounds when a two-element vector is resized.
  std::vector<uint8_t> bmp(60, 0);
  bmp[0] = 'B';
  bmp[1] = 'M';
  bmp[10] = 54; // pixel offset
  bmp[14] = 40; // DIB header size

  const std::vector<ChecksumCheck> checks = checks_for(bmp);
  CHECK(checks.empty());
  CHECK(checksum_summary(checks).find("nothing") != std::string::npos);
}

TEST(a_truncated_file_yields_no_false_checks) {
  const std::vector<uint8_t> whole = make_png(false);
  for (size_t length = 0; length < whole.size(); ++length) {
    const std::vector<uint8_t> prefix(whole.begin(),
                                      whole.begin() +
                                          static_cast<long>(length));
    for (const ChecksumCheck &check : checks_for(prefix)) {
      // Anything reported must have been fully readable.
      CHECK(check.covers_end <= prefix.size());
      CHECK(check.offset + 4 <= prefix.size());
    }
  }
}
