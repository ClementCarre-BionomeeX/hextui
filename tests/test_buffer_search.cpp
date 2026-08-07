#include "buffer.h"
#include "search.h"
#include "temp_file.h"
#include "test_harness.h"

#include <string>

namespace {

Buffer make_buffer(const TempFile &file, size_t chunk = 1024) {
  return Buffer(file.str(), [] {}, chunk);
}

// scanForward/scanBackward read the file in 64 KiB blocks. Anything that has
// to straddle that boundary is built around this number.
constexpr size_t kBlock = 1u << 16;

} // namespace

TEST(finds_a_pattern_forwards) {
  TempFile file("....PNG....PNG..");
  Buffer buffer = make_buffer(file);
  const SearchPattern p = parse_pattern("\"PNG\"");

  size_t hit = 0;
  CHECK(buffer.findNext(0, p, hit));
  CHECK_EQ(hit, size_t{4});

  CHECK(buffer.findNext(hit, p, hit));
  CHECK_EQ(hit, size_t{11});

  CHECK(buffer.findNext(hit, p, hit));
  CHECK_EQ(hit, size_t{4}); // Wrapped around.
}

TEST(finds_a_pattern_backwards) {
  TempFile file("....PNG....PNG..");
  Buffer buffer = make_buffer(file);
  const SearchPattern p = parse_pattern("\"PNG\"");

  size_t hit = 0;
  CHECK(buffer.findPrev(15, p, hit));
  CHECK_EQ(hit, size_t{11});

  CHECK(buffer.findPrev(hit, p, hit));
  CHECK_EQ(hit, size_t{4});

  CHECK(buffer.findPrev(hit, p, hit));
  CHECK_EQ(hit, size_t{11}); // Wrapped around.
}

TEST(reports_a_pattern_that_is_absent) {
  TempFile file("aaaaaaaaaaaaaaaa");
  Buffer buffer = make_buffer(file);

  size_t hit = 12345;
  CHECK(!buffer.findNext(0, parse_pattern("\"zzz\""), hit));
  CHECK(!buffer.findPrev(0, parse_pattern("\"zzz\""), hit));
  CHECK_EQ(hit, size_t{12345}); // Left untouched on a miss.
}

TEST(a_pattern_longer_than_the_file_is_not_found) {
  TempFile file("ab");
  Buffer buffer = make_buffer(file);

  size_t hit = 0;
  CHECK(!buffer.findNext(0, parse_pattern("\"abcdef\""), hit));
  CHECK(!buffer.findPrev(0, parse_pattern("\"abcdef\""), hit));
}

TEST(search_honours_wildcards) {
  TempFile file(std::string("..\x4f\x00\x4f..\x4f\xff\x4f..", 12));
  Buffer buffer = make_buffer(file);
  const SearchPattern p = parse_pattern("4f ?? 4f");

  size_t hit = 0;
  CHECK(buffer.findNext(0, p, hit));
  CHECK_EQ(hit, size_t{2});
  CHECK(buffer.findNext(hit, p, hit));
  CHECK_EQ(hit, size_t{7});
}

// The block-overlap logic is the part of the scan most likely to be wrong:
// a match that straddles a read boundary must still be found.
TEST(finds_a_match_straddling_a_block_boundary) {
  const size_t at = kBlock - 2; // Spans bytes kBlock-2 .. kBlock+1
  std::string contents(kBlock * 2, 'a');
  contents.replace(at, 4, "ZZZZ");

  TempFile file(contents);
  Buffer buffer = make_buffer(file);
  const SearchPattern p = parse_pattern("\"ZZZZ\"");

  size_t hit = 0;
  CHECK(buffer.findNext(0, p, hit));
  CHECK_EQ(hit, at);

  CHECK(buffer.findPrev(contents.size() - 1, p, hit));
  CHECK_EQ(hit, at);
}

TEST(finds_a_match_at_the_very_start_and_end) {
  std::string contents(kBlock + 100, 'a');
  contents.replace(0, 2, "ZZ");
  contents.replace(contents.size() - 2, 2, "YY");

  TempFile file(contents);
  Buffer buffer = make_buffer(file);

  size_t hit = 0;
  // findNext skips the byte under the cursor, so wrapping is what reaches 0.
  CHECK(buffer.findNext(5, parse_pattern("\"ZZ\""), hit));
  CHECK_EQ(hit, size_t{0});

  CHECK(buffer.findNext(0, parse_pattern("\"YY\""), hit));
  CHECK_EQ(hit, contents.size() - 2);
}

TEST(matches_in_window_covers_what_is_on_screen) {
  TempFile file("..PNG......PNG..");
  Buffer buffer = make_buffer(file);
  const SearchPattern p = parse_pattern("\"PNG\"");

  std::vector<size_t> hits = buffer.matchesInWindow(0, 16, p);
  CHECK_EQ(hits.size(), size_t{2});
  if (hits.size() == 2) {
    CHECK_EQ(hits[0], size_t{2});
    CHECK_EQ(hits[1], size_t{11});
  }

  // A match beginning just before the window still colours bytes inside it.
  std::vector<size_t> overlapping = buffer.matchesInWindow(3, 5, p);
  CHECK_EQ(overlapping.size(), size_t{1});
  if (!overlapping.empty()) {
    CHECK_EQ(overlapping[0], size_t{2});
  }
}

TEST(an_invalid_pattern_finds_nothing) {
  TempFile file("whatever content");
  Buffer buffer = make_buffer(file);
  const SearchPattern bad = parse_pattern("nonsense!");
  CHECK(!bad.valid());

  size_t hit = 0;
  CHECK(!buffer.findNext(0, bad, hit));
  CHECK(!buffer.findPrev(0, bad, hit));
  CHECK(buffer.matchesInWindow(0, 16, bad).empty());
}

TEST(search_on_an_empty_file_is_not_a_crash) {
  TempFile file("");
  Buffer buffer = make_buffer(file);

  size_t hit = 0;
  CHECK(!buffer.findNext(0, parse_pattern("\"a\""), hit));
  CHECK(!buffer.findPrev(0, parse_pattern("\"a\""), hit));
  CHECK(buffer.matchesInWindow(0, 16, parse_pattern("\"a\"")).empty());
}
