#include "inspect.h"
#include "test_harness.h"

#include <cmath>
#include <cstdint>
#include <string>

TEST(float16_decodes_the_known_values) {
  const unsigned char one[2] = {0x00, 0x3C}; // 1.0 little-endian
  CHECK(load_float16(one, Endianness::Little) == 1.0f);

  const unsigned char one_be[2] = {0x3C, 0x00};
  CHECK(load_float16(one_be, Endianness::Big) == 1.0f);

  const unsigned char minus_two[2] = {0x00, 0xC0};
  CHECK(load_float16(minus_two, Endianness::Little) == -2.0f);

  const unsigned char zero[2] = {0x00, 0x00};
  CHECK(load_float16(zero, Endianness::Little) == 0.0f);

  const unsigned char half[2] = {0x00, 0x38};
  CHECK(load_float16(half, Endianness::Little) == 0.5f);
}

TEST(float16_handles_infinity_and_nan) {
  const unsigned char inf[2] = {0x00, 0x7C};
  CHECK(std::isinf(load_float16(inf, Endianness::Little)));

  const unsigned char nan_bits[2] = {0x01, 0x7C};
  CHECK(std::isnan(load_float16(nan_bits, Endianness::Little)));
}

TEST(unix_time_formats_plausible_dates_only) {
  CHECK_EQ(format_unix_time(0), std::string("1970-01-01T00:00:00Z"));
  CHECK_EQ(format_unix_time(1000000000), std::string("2001-09-09T01:46:40Z"));

  // Out of range means "these bytes are not a date".
  CHECK_EQ(format_unix_time(-1), std::string(""));
  CHECK_EQ(format_unix_time(999999999999LL), std::string(""));
}

TEST(filetime_converts_from_1601) {
  // 1601-01-01 itself is before the Unix epoch, so it is rejected.
  CHECK_EQ(format_filetime(0), std::string(""));

  // 11644473600 seconds of 100ns ticks == 1970-01-01.
  const uint64_t epoch = 11644473600ULL * 10000000ULL;
  CHECK_EQ(format_filetime(epoch), std::string("1970-01-01T00:00:00Z"));
}

TEST(dos_time_unpacks_date_and_time) {
  // 2024-03-15 10:30:00 -> date=(2024-1980)<<9 | 3<<5 | 15, time=10<<11|30<<5|0
  const uint32_t date = (44u << 9) | (3u << 5) | 15u;
  const uint32_t time = (10u << 11) | (30u << 5) | 0u;
  CHECK_EQ(format_dos_time((date << 16) | time),
           std::string("2024-03-15T10:30:00Z"));

  // Month 0 is not a date.
  const uint32_t bad_date = (44u << 9) | (0u << 5) | 15u;
  CHECK_EQ(format_dos_time((bad_date << 16) | time), std::string(""));
}

TEST(guid_uses_the_mixed_endian_layout) {
  const unsigned char raw[16] = {0x78, 0x56, 0x34, 0x12, 0x34, 0x12, 0x78, 0x56,
                                 0x9a, 0xbc, 0xde, 0xf0, 0x12, 0x34, 0x56, 0x78};
  CHECK_EQ(format_guid(raw, Endianness::Little),
           std::string("12345678-1234-5678-9abc-def012345678"));
}

TEST(leb128_decodes_and_reports_its_width) {
  uint64_t value = 0;
  size_t used = 0;

  const unsigned char one[] = {0x01};
  CHECK(decode_leb128(one, 1, value, used));
  CHECK_EQ(value, uint64_t{1});
  CHECK_EQ(used, size_t{1});

  // 624485 == 0xE5 0x8E 0x26, the canonical Wikipedia example.
  const unsigned char big[] = {0xE5, 0x8E, 0x26};
  CHECK(decode_leb128(big, 3, value, used));
  CHECK_EQ(value, uint64_t{624485});
  CHECK_EQ(used, size_t{3});

  const unsigned char with_tail[] = {0x80, 0x01, 0xFF, 0xFF};
  CHECK(decode_leb128(with_tail, 4, value, used));
  CHECK_EQ(value, uint64_t{128});
  CHECK_EQ(used, size_t{2}); // Stops at the terminator.
}

TEST(leb128_rejects_truncated_and_overlong_input) {
  uint64_t value = 0;
  size_t used = 0;

  // Every byte has the continuation bit set: never terminates.
  const unsigned char truncated[] = {0x80, 0x80, 0x80};
  CHECK(!decode_leb128(truncated, 3, value, used));
  CHECK(!decode_leb128(truncated, 0, value, used));

  const unsigned char overlong[] = {0x80, 0x80, 0x80, 0x80, 0x80,
                                    0x80, 0x80, 0x80, 0x80, 0x80};
  CHECK(!decode_leb128(overlong, sizeof(overlong), value, used));
}

TEST(number_bases_render_with_prefixes) {
  CHECK_EQ(format_unsigned(255, NumberBase::Decimal), std::string("255"));
  CHECK_EQ(format_unsigned(255, NumberBase::Hex), std::string("0xff"));
  CHECK_EQ(format_unsigned(255, NumberBase::Octal), std::string("0o377"));
  CHECK_EQ(format_unsigned(5, NumberBase::Binary), std::string("0b101"));
  CHECK_EQ(format_unsigned(0, NumberBase::Binary), std::string("0b0"));
}

// A negative value should read as -0x2a, not as a two's-complement blob.
TEST(signed_values_keep_their_sign_in_every_base) {
  CHECK_EQ(format_signed(-42, NumberBase::Decimal), std::string("-42"));
  CHECK_EQ(format_signed(-42, NumberBase::Hex), std::string("-0x2a"));
  CHECK_EQ(format_signed(-5, NumberBase::Binary), std::string("-0b101"));
  CHECK_EQ(format_signed(42, NumberBase::Hex), std::string("0x2a"));
}

TEST(int64_min_does_not_overflow_when_negated) {
  const int64_t low = INT64_MIN;
  CHECK_EQ(format_signed(low, NumberBase::Hex),
           std::string("-0x8000000000000000"));
  CHECK_EQ(format_signed(low, NumberBase::Decimal),
           std::string("-9223372036854775808"));
}

TEST(cycling_bases_returns_to_the_start) {
  NumberBase b = NumberBase::Decimal;
  for (int i = 0; i < 4; ++i) {
    b = next_number_base(b);
  }
  CHECK(b == NumberBase::Decimal);
}
