#include "hash.h"
#include "test_harness.h"

#include <cstring>
#include <string>
#include <vector>

namespace {

std::vector<uint8_t> bytes_of(const std::string &text) {
  return std::vector<uint8_t>(text.begin(), text.end());
}

// Every expected value below comes from the published vectors (RFC 1321 for
// MD5, RFC 3174 / FIPS 180 for SHA), not from running this code.
std::string md5_of(const std::string &text) {
  Md5 digest;
  const auto data = bytes_of(text);
  digest.update(data.data(), data.size());
  return digest.hex();
}

std::string sha1_of(const std::string &text) {
  Sha1 digest;
  const auto data = bytes_of(text);
  digest.update(data.data(), data.size());
  return digest.hex();
}

std::string sha256_of(const std::string &text) {
  Sha256 digest;
  const auto data = bytes_of(text);
  digest.update(data.data(), data.size());
  return digest.hex();
}

std::string crc32_of(const std::string &text) {
  Crc32 digest;
  const auto data = bytes_of(text);
  digest.update(data.data(), data.size());
  return digest.hex();
}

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

} // namespace

TEST(md5_matches_rfc1321_vectors) {
  CHECK_EQ(md5_of(""), std::string("d41d8cd98f00b204e9800998ecf8427e"));
  CHECK_EQ(md5_of("a"), std::string("0cc175b9c0f1b6a831c399e269772661"));
  CHECK_EQ(md5_of("abc"), std::string("900150983cd24fb0d6963f7d28e17f72"));
  CHECK_EQ(md5_of("message digest"),
           std::string("f96b697d7cb7938d525a2f31aaf161d0"));
  CHECK_EQ(md5_of("abcdefghijklmnopqrstuvwxyz"),
           std::string("c3fcd3d76192e4007dfb496cca67e13b"));
  CHECK_EQ(md5_of("12345678901234567890123456789012345678901234567890123456"
                  "789012345678901234567890"),
           std::string("57edf4a22be3c955ac49da2e2107b67a"));
}

TEST(sha1_matches_published_vectors) {
  CHECK_EQ(sha1_of(""),
           std::string("da39a3ee5e6b4b0d3255bfef95601890afd80709"));
  CHECK_EQ(sha1_of("abc"),
           std::string("a9993e364706816aba3e25717850c26c9cd0d89d"));
  CHECK_EQ(sha1_of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
           std::string("84983e441c3bd26ebaae4aa1f95129e5e54670f1"));
}

TEST(sha256_matches_published_vectors) {
  CHECK_EQ(
      sha256_of(""),
      std::string(
          "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
  CHECK_EQ(
      sha256_of("abc"),
      std::string(
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  CHECK_EQ(
      sha256_of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
      std::string(
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
}

TEST(crc32_matches_known_values) {
  // "123456789" is the standard check value for CRC-32/ISO-HDLC.
  CHECK_EQ(crc32_of("123456789"), std::string("cbf43926"));
  CHECK_EQ(crc32_of(""), std::string("00000000"));
  CHECK_EQ(crc32_of("The quick brown fox jumps over the lazy dog"),
           std::string("414fa339"));
}

// The block plumbing has to give the same answer no matter how the input is
// chopped up, which is exactly what a streaming digest is for.
TEST(digests_are_independent_of_chunking) {
  std::vector<uint8_t> data(1000);
  for (size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<uint8_t>(i * 7 + 3);
  }

  Sha256 whole;
  whole.update(data.data(), data.size());
  const std::string expected = whole.hex();

  // Chunk sizes chosen to straddle the 64-byte block boundary awkwardly.
  for (size_t chunk : {size_t{1}, size_t{7}, size_t{63}, size_t{64},
                       size_t{65}, size_t{511}}) {
    Sha256 piecewise;
    for (size_t pos = 0; pos < data.size(); pos += chunk) {
      piecewise.update(data.data() + pos, std::min(chunk, data.size() - pos));
    }
    CHECK_EQ(piecewise.hex(), expected);
  }
}

// A message of exactly 56 bytes forces the padding into a second block, which
// is the case a hand-written implementation gets wrong.
TEST(digests_handle_the_padding_boundary) {
  CHECK_EQ(sha256_of(std::string(55, 'a')),
           std::string("9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1"
                       "e910f734318"));
  CHECK_EQ(sha256_of(std::string(56, 'a')),
           std::string("b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef797"
                       "0686ec6738a"));
  CHECK_EQ(sha256_of(std::string(64, 'a')),
           std::string("ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337"
                       "df154668eb"));
}

TEST(hash_range_covers_only_the_requested_bytes) {
  const std::vector<uint8_t> data = bytes_of("XXXabcYYY");

  const Digests digests = hash_range(reader_over(data), 3, 3);
  CHECK_EQ(digests.bytes, size_t{3});
  CHECK_EQ(digests.md5, std::string("900150983cd24fb0d6963f7d28e17f72"));
  CHECK_EQ(
      digests.sha256,
      std::string(
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
}

TEST(hash_range_stops_at_the_end_of_a_short_file) {
  const std::vector<uint8_t> data = bytes_of("abc");

  // Asking for more than exists hashes what is there rather than padding.
  const Digests digests = hash_range(reader_over(data), 0, 1000);
  CHECK_EQ(digests.bytes, size_t{3});
  CHECK_EQ(digests.md5, std::string("900150983cd24fb0d6963f7d28e17f72"));
}
