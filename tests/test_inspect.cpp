#include "inspect.h"
#include "test_harness.h"

#include <cstdint>
#include <limits>

namespace {
// 0x0102 little-endian is 513; big-endian it is 258.
const unsigned char kPair[2] = {0x02, 0x01};
const unsigned char kQuad[4] = {0x78, 0x56, 0x34, 0x12};
const unsigned char kOctet[8] = {0x08, 0x07, 0x06, 0x05,
                                 0x04, 0x03, 0x02, 0x01};
} // namespace

TEST(unsigned_respects_byte_order) {
  CHECK_EQ(load_unsigned(kPair, 2, Endianness::Little), uint64_t{0x0102});
  CHECK_EQ(load_unsigned(kPair, 2, Endianness::Big), uint64_t{0x0201});

  CHECK_EQ(load_unsigned(kQuad, 4, Endianness::Little), uint64_t{0x12345678});
  CHECK_EQ(load_unsigned(kQuad, 4, Endianness::Big), uint64_t{0x78563412});

  CHECK_EQ(load_unsigned(kOctet, 8, Endianness::Little),
           uint64_t{0x0102030405060708ULL});
  CHECK_EQ(load_unsigned(kOctet, 8, Endianness::Big),
           uint64_t{0x0807060504030201ULL});
}

TEST(single_bytes_are_order_independent) {
  const unsigned char one[1] = {0xFE};
  CHECK_EQ(load_unsigned(one, 1, Endianness::Little), uint64_t{0xFE});
  CHECK_EQ(load_unsigned(one, 1, Endianness::Big), uint64_t{0xFE});
  CHECK_EQ(load_signed(one, 1, Endianness::Little), int64_t{-2});
  CHECK_EQ(load_signed(one, 1, Endianness::Big), int64_t{-2});
}

TEST(signed_values_are_sign_extended) {
  const unsigned char neg16[2] = {0xFF, 0xFF}; // -1 either way round
  CHECK_EQ(load_signed(neg16, 2, Endianness::Little), int64_t{-1});
  CHECK_EQ(load_signed(neg16, 2, Endianness::Big), int64_t{-1});

  const unsigned char neg32[4] = {0x00, 0x00, 0x00, 0x80}; // INT32_MIN as LE
  CHECK_EQ(load_signed(neg32, 4, Endianness::Little),
           int64_t{std::numeric_limits<int32_t>::min()});
  CHECK_EQ(load_signed(neg32, 4, Endianness::Big), int64_t{0x80});

  const unsigned char pos[2] = {0x7F, 0x00};
  CHECK_EQ(load_signed(pos, 2, Endianness::Little), int64_t{127});
}

TEST(signed_64_bit_edges) {
  const unsigned char min64[8] = {0, 0, 0, 0, 0, 0, 0, 0x80};
  CHECK_EQ(load_signed(min64, 8, Endianness::Little),
           std::numeric_limits<int64_t>::min());

  const unsigned char all_ones[8] = {0xFF, 0xFF, 0xFF, 0xFF,
                                     0xFF, 0xFF, 0xFF, 0xFF};
  CHECK_EQ(load_signed(all_ones, 8, Endianness::Little), int64_t{-1});
}

TEST(floats_respect_byte_order) {
  // 1.0f is 0x3F800000; little-endian on the wire that is 00 00 80 3F.
  const unsigned char one_le[4] = {0x00, 0x00, 0x80, 0x3F};
  CHECK(load_float(one_le, Endianness::Little) == 1.0f);

  const unsigned char one_be[4] = {0x3F, 0x80, 0x00, 0x00};
  CHECK(load_float(one_be, Endianness::Big) == 1.0f);

  // 1.0 is 0x3FF0000000000000.
  const unsigned char d_le[8] = {0, 0, 0, 0, 0, 0, 0xF0, 0x3F};
  CHECK(load_double(d_le, Endianness::Little) == 1.0);

  const unsigned char d_be[8] = {0x3F, 0xF0, 0, 0, 0, 0, 0, 0};
  CHECK(load_double(d_be, Endianness::Big) == 1.0);
}
