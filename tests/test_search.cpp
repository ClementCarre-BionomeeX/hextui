#include "search.h"
#include "test_harness.h"

#include <string>

namespace {

std::vector<uint8_t> bytes_of(const std::string &input) {
  return parse_pattern(input).bytes;
}

} // namespace

TEST(parses_hex_bytes) {
  SearchPattern p = parse_pattern("de ad be ef");
  CHECK(p.valid());
  CHECK_EQ(p.size(), size_t{4});
  CHECK_EQ(static_cast<int>(p.bytes[0]), 0xDE);
  CHECK_EQ(static_cast<int>(p.bytes[3]), 0xEF);
  CHECK_EQ(p.display, std::string("de ad be ef"));
}

TEST(hex_whitespace_is_optional) {
  CHECK(bytes_of("deadbeef") == bytes_of("de ad be ef"));
  CHECK(bytes_of("  DEAD  BEEF  ") == bytes_of("de ad be ef"));
}

TEST(parses_wildcards) {
  SearchPattern p = parse_pattern("4f ?? 4f");
  CHECK(p.valid());
  CHECK_EQ(p.size(), size_t{3});
  CHECK(!p.wildcard[0]);
  CHECK(p.wildcard[1]);
  CHECK(!p.wildcard[2]);
}

TEST(parses_quoted_text) {
  SearchPattern p = parse_pattern("\"PNG\"");
  CHECK(p.valid());
  CHECK_EQ(p.size(), size_t{3});
  CHECK_EQ(static_cast<int>(p.bytes[0]), 'P');
  CHECK_EQ(static_cast<int>(p.bytes[2]), 'G');
}

// Every bad input has to come back as an error, never an exception: this is
// fed straight from the keyboard.
TEST(rejects_bad_patterns_without_throwing) {
  CHECK(!parse_pattern("").valid());
  CHECK(!parse_pattern("   ").valid());
  CHECK(!parse_pattern("xyz").valid());
  CHECK(!parse_pattern("d").valid());       // Odd digit count
  CHECK(!parse_pattern("de a").valid());    // Odd digit count
  CHECK(!parse_pattern("\"unterminated").valid());
  CHECK(!parse_pattern("\"\"").valid());    // Empty text
  CHECK(!parse_pattern("?").valid());       // Half a wildcard
  CHECK(!parse_pattern("de ?f").valid());

  for (const char *bad : {"", "xyz", "d", "?"}) {
    CHECK(!parse_pattern(bad).error.empty());
  }
}

TEST(matches_at_respects_wildcards) {
  const SearchPattern p = parse_pattern("4f ?? 4f");
  const uint8_t yes[] = {0x4F, 0x00, 0x4F};
  const uint8_t also[] = {0x4F, 0xFF, 0x4F};
  const uint8_t no[] = {0x4F, 0x00, 0x50};
  CHECK(p.matches_at(yes));
  CHECK(p.matches_at(also));
  CHECK(!p.matches_at(no));
}
