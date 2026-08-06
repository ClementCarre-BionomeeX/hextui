#include "test_harness.h"
#include "utils.h"

// Regression: a lone surrogate used to escape utf8::utf16to8 as an uncaught
// utf8::invalid_utf16 and abort the whole program on startup.
TEST(unpaired_high_surrogate_is_reported_not_thrown) {
  CHECK_EQ(utf16_to_utf8(0xD800, 0x0041), std::string("Invalid UTF-16"));
  CHECK_EQ(utf16_to_utf8(0xD800, 0x0000), std::string("Invalid UTF-16"));
  CHECK_EQ(utf16_to_utf8(0xDBFF, 0xFFFF), std::string("Invalid UTF-16"));
}

TEST(unpaired_low_surrogate_is_reported) {
  CHECK_EQ(utf16_to_utf8(0xDC00, 0x0000), std::string("Invalid UTF-16"));
  CHECK_EQ(utf16_to_utf8(0xDFFF, 0x0041), std::string("Invalid UTF-16"));
}

TEST(ascii_round_trips) {
  CHECK_EQ(utf16_to_utf8(0x0041), std::string("A"));
  CHECK_EQ(utf16_to_utf8(0x007A), std::string("z"));
}

TEST(bmp_characters_encode) {
  CHECK_EQ(utf16_to_utf8(0x00E9), std::string("\xc3\xa9"));     // e-acute
  CHECK_EQ(utf16_to_utf8(0x20AC), std::string("\xe2\x82\xac")); // euro sign
}

TEST(valid_surrogate_pair_encodes) {
  // U+1F600 GRINNING FACE
  CHECK_EQ(utf16_to_utf8(0xD83D, 0xDE00), std::string("\xf0\x9f\x98\x80"));
}
