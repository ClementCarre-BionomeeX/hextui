#include "hash.h"

#include <algorithm>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <vector>

namespace {

uint32_t rotl(uint32_t v, int n) {
  return (v << n) | (v >> (32 - n));
}
uint32_t rotr(uint32_t v, int n) {
  return (v >> n) | (v << (32 - n));
}

uint32_t load_le32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

uint32_t load_be32(const uint8_t *p) {
  return (static_cast<uint32_t>(p[0]) << 24) |
         (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

std::string to_hex(const uint8_t *bytes, size_t n) {
  std::ostringstream out;
  out << std::hex << std::setfill('0');
  for (size_t i = 0; i < n; ++i) {
    out << std::setw(2) << static_cast<unsigned>(bytes[i]);
  }
  return out.str();
}

// Serialises `count` words, most significant byte first.
std::string words_to_hex_be(const uint32_t *words, size_t count) {
  std::vector<uint8_t> bytes(count * 4);
  for (size_t i = 0; i < count; ++i) {
    bytes[i * 4 + 0] = static_cast<uint8_t>(words[i] >> 24);
    bytes[i * 4 + 1] = static_cast<uint8_t>(words[i] >> 16);
    bytes[i * 4 + 2] = static_cast<uint8_t>(words[i] >> 8);
    bytes[i * 4 + 3] = static_cast<uint8_t>(words[i]);
  }
  return to_hex(bytes.data(), bytes.size());
}

const uint32_t kMd5K[64] = {
    0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu, 0xf57c0fafu,
    0x4787c62au, 0xa8304613u, 0xfd469501u, 0x698098d8u, 0x8b44f7afu,
    0xffff5bb1u, 0x895cd7beu, 0x6b901122u, 0xfd987193u, 0xa679438eu,
    0x49b40821u, 0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau,
    0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u, 0x21e1cde6u,
    0xc33707d6u, 0xf4d50d87u, 0x455a14edu, 0xa9e3e905u, 0xfcefa3f8u,
    0x676f02d9u, 0x8d2a4c8au, 0xfffa3942u, 0x8771f681u, 0x6d9d6122u,
    0xfde5380cu, 0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
    0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u, 0xd9d4d039u,
    0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u, 0xf4292244u, 0x432aff97u,
    0xab9423a7u, 0xfc93a039u, 0x655b59c3u, 0x8f0ccc92u, 0xffeff47du,
    0x85845dd1u, 0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u,
    0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u};

const int kMd5Shift[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7,
                           12, 17, 22, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,
                           14, 20, 5,  9, 14, 20, 4,  11, 16, 23, 4, 11, 16,
                           23, 4,  11, 16, 23, 4,  11, 16, 23, 6, 10, 15, 21,
                           6,  10, 15, 21, 6,  10, 15, 21, 6, 10, 15, 21};

const uint32_t kSha256K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu,
    0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u,
    0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u,
    0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u,
    0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u,
    0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u, 0x1e376c08u,
    0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu,
    0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};

} // namespace

// --------------------------------------------------------------------------
// Block plumbing
// --------------------------------------------------------------------------

void BlockDigest::update(const uint8_t *data, size_t size) {
  total_ += size;
  while (size > 0) {
    const size_t take = std::min(size, sizeof(buffer_) - pending_);
    std::memcpy(buffer_ + pending_, data, take);
    pending_ += take;
    data += take;
    size -= take;
    if (pending_ == sizeof(buffer_)) {
      transform(buffer_);
      pending_ = 0;
    }
  }
}

void BlockDigest::pad(bool little_endian_length) {
  // Captured before padding: update() below would otherwise fold the padding
  // itself into the length.
  const uint64_t bits = total_ * 8;

  const uint8_t marker = 0x80;
  update(&marker, 1);

  const uint8_t zero = 0;
  while (pending_ != 56) {
    update(&zero, 1);
  }

  uint8_t length[8];
  for (int i = 0; i < 8; ++i) {
    const int shift = little_endian_length ? (8 * i) : (56 - 8 * i);
    length[i] = static_cast<uint8_t>(bits >> shift);
  }
  update(length, sizeof(length));
}

// --------------------------------------------------------------------------
// CRC-32 (IEEE 802.3, the one zip and PNG use)
// --------------------------------------------------------------------------

void Crc32::update(const uint8_t *data, size_t size) {
  static const std::vector<uint32_t> table = [] {
    std::vector<uint32_t> t(256);
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) {
        c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
      }
      t[i] = c;
    }
    return t;
  }();

  for (size_t i = 0; i < size; ++i) {
    state_ = table[(state_ ^ data[i]) & 0xFF] ^ (state_ >> 8);
  }
}

uint32_t Crc32::value() const { return state_ ^ 0xFFFFFFFFu; }

std::string Crc32::hex() const {
  std::ostringstream out;
  out << std::hex << std::setfill('0') << std::setw(8) << value();
  return out.str();
}

// --------------------------------------------------------------------------
// MD5
// --------------------------------------------------------------------------

void Md5::transform(const uint8_t block[64]) {
  uint32_t m[16];
  for (int i = 0; i < 16; ++i) {
    m[i] = load_le32(block + i * 4);
  }

  uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];

  for (int i = 0; i < 64; ++i) {
    uint32_t f = 0;
    int g = 0;
    if (i < 16) {
      f = (b & c) | (~b & d);
      g = i;
    } else if (i < 32) {
      f = (d & b) | (~d & c);
      g = (5 * i + 1) % 16;
    } else if (i < 48) {
      f = b ^ c ^ d;
      g = (3 * i + 5) % 16;
    } else {
      f = c ^ (b | ~d);
      g = (7 * i) % 16;
    }

    const uint32_t temp = d;
    d = c;
    c = b;
    b = b + rotl(a + f + kMd5K[i] + m[g], kMd5Shift[i]);
    a = temp;
  }

  state_[0] += a;
  state_[1] += b;
  state_[2] += c;
  state_[3] += d;
}

std::string Md5::hex() {
  pad(/*little_endian_length=*/true);

  uint8_t out[16];
  for (int i = 0; i < 4; ++i) {
    out[i * 4 + 0] = static_cast<uint8_t>(state_[i]);
    out[i * 4 + 1] = static_cast<uint8_t>(state_[i] >> 8);
    out[i * 4 + 2] = static_cast<uint8_t>(state_[i] >> 16);
    out[i * 4 + 3] = static_cast<uint8_t>(state_[i] >> 24);
  }
  return to_hex(out, sizeof(out));
}

// --------------------------------------------------------------------------
// SHA-1
// --------------------------------------------------------------------------

void Sha1::transform(const uint8_t block[64]) {
  uint32_t w[80];
  for (int i = 0; i < 16; ++i) {
    w[i] = load_be32(block + i * 4);
  }
  for (int i = 16; i < 80; ++i) {
    w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
  }

  uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3],
           e = state_[4];

  for (int i = 0; i < 80; ++i) {
    uint32_t f = 0, k = 0;
    if (i < 20) {
      f = (b & c) | (~b & d);
      k = 0x5A827999u;
    } else if (i < 40) {
      f = b ^ c ^ d;
      k = 0x6ED9EBA1u;
    } else if (i < 60) {
      f = (b & c) | (b & d) | (c & d);
      k = 0x8F1BBCDCu;
    } else {
      f = b ^ c ^ d;
      k = 0xCA62C1D6u;
    }

    const uint32_t temp = rotl(a, 5) + f + e + k + w[i];
    e = d;
    d = c;
    c = rotl(b, 30);
    b = a;
    a = temp;
  }

  state_[0] += a;
  state_[1] += b;
  state_[2] += c;
  state_[3] += d;
  state_[4] += e;
}

std::string Sha1::hex() {
  pad(/*little_endian_length=*/false);
  return words_to_hex_be(state_, 5);
}

// --------------------------------------------------------------------------
// SHA-256
// --------------------------------------------------------------------------

void Sha256::transform(const uint8_t block[64]) {
  uint32_t w[64];
  for (int i = 0; i < 16; ++i) {
    w[i] = load_be32(block + i * 4);
  }
  for (int i = 16; i < 64; ++i) {
    const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }

  uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
  uint32_t e = state_[4], f = state_[5], g = state_[6], h = state_[7];

  for (int i = 0; i < 64; ++i) {
    const uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
    const uint32_t ch = (e & f) ^ (~e & g);
    const uint32_t temp1 = h + s1 + ch + kSha256K[i] + w[i];
    const uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
    const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    const uint32_t temp2 = s0 + maj;

    h = g;
    g = f;
    f = e;
    e = d + temp1;
    d = c;
    c = b;
    b = a;
    a = temp1 + temp2;
  }

  state_[0] += a;
  state_[1] += b;
  state_[2] += c;
  state_[3] += d;
  state_[4] += e;
  state_[5] += f;
  state_[6] += g;
  state_[7] += h;
}

std::string Sha256::hex() {
  pad(/*little_endian_length=*/false);
  return words_to_hex_be(state_, 8);
}

// --------------------------------------------------------------------------
// Hashing a range of a file
// --------------------------------------------------------------------------

Digests hash_range(const BlockReader &read, size_t start, size_t length) {
  Crc32 crc;
  Md5 md5;
  Sha1 sha1;
  Sha256 sha256;

  constexpr size_t kBlock = 1u << 16;
  std::vector<uint8_t> block(kBlock);

  size_t done = 0;
  while (done < length) {
    const size_t want = std::min(kBlock, length - done);
    const size_t got = read(start + done, block.data(), want);
    if (got == 0) {
      break; // Short file: hash what is actually there.
    }
    crc.update(block.data(), got);
    md5.update(block.data(), got);
    sha1.update(block.data(), got);
    sha256.update(block.data(), got);
    done += got;
  }

  Digests out;
  out.bytes = done;
  out.crc32 = crc.hex();
  out.md5 = md5.hex();
  out.sha1 = sha1.hex();
  out.sha256 = sha256.hex();
  return out;
}
