#pragma once

#include "reader.h"

#include <cstddef>
#include <cstdint>
#include <string>

// Digests, streaming, so hashing a file never means holding one in memory.
//
// Written out rather than pulled in: hextui has no runtime dependencies beyond
// FTXUI, and linking OpenSSL to answer "is this the file I think it is" would
// be a poor trade. Every one of these is checked against the published test
// vectors in tests/test_hash.cpp.

// Common 64-byte block plumbing. Subclasses only supply the compression
// function and how to serialise the state.
class BlockDigest {
public:
  virtual ~BlockDigest() = default;
  void update(const uint8_t *data, size_t size);

protected:
  virtual void transform(const uint8_t block[64]) = 0;

  // Appends the 0x80 marker, the zero padding and the message length. MD5
  // writes that length little-endian; the SHA family writes it big-endian.
  void pad(bool little_endian_length);

  uint8_t buffer_[64] = {};
  size_t pending_ = 0;
  uint64_t total_ = 0;
};

class Crc32 {
public:
  void update(const uint8_t *data, size_t size);
  uint32_t value() const;
  std::string hex() const;

private:
  uint32_t state_ = 0xFFFFFFFFu;
};

class Md5 : public BlockDigest {
public:
  std::string hex();

protected:
  void transform(const uint8_t block[64]) override;

private:
  uint32_t state_[4] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u};
};

class Sha1 : public BlockDigest {
public:
  std::string hex();

protected:
  void transform(const uint8_t block[64]) override;

private:
  uint32_t state_[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u,
                        0xC3D2E1F0u};
};

class Sha256 : public BlockDigest {
public:
  std::string hex();

protected:
  void transform(const uint8_t block[64]) override;

private:
  uint32_t state_[8] = {0x6A09E667u, 0xBB67AE85u, 0x3C6EF372u, 0xA54FF53Au,
                        0x510E527Fu, 0x9B05688Cu, 0x1F83D9ABu, 0x5BE0CD19u};
};

struct Digests {
  size_t bytes = 0;
  std::string crc32;
  std::string md5;
  std::string sha1;
  std::string sha256;
};

// Hashes [start, start + length) in one pass, reading in blocks.
Digests hash_range(const BlockReader &read, size_t start, size_t length);
