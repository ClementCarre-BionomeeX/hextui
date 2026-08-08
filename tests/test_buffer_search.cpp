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

  std::vector<ByteRange> hits = buffer.matchesInWindow(0, 16, p);
  CHECK_EQ(hits.size(), size_t{2});
  if (hits.size() == 2) {
    CHECK_EQ(hits[0].begin, size_t{2});
    CHECK_EQ(hits[0].end, size_t{5});
    CHECK_EQ(hits[1].begin, size_t{11});
    CHECK_EQ(hits[1].end, size_t{14});
  }

  // A match beginning just before the window still colours bytes inside it.
  std::vector<ByteRange> overlapping = buffer.matchesInWindow(3, 5, p);
  CHECK_EQ(overlapping.size(), size_t{1});
  if (!overlapping.empty()) {
    CHECK_EQ(overlapping[0].begin, size_t{2});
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
  CHECK(!buffer.findNext(0, parse_pattern("re:a+"), hit));
  CHECK(!buffer.findPrev(0, parse_pattern("re:a+"), hit));
}

// ---------------------------------------------------------------- regex

TEST(finds_a_regex_forwards_and_backwards) {
  TempFile file("..v1.2..v3.44..");
  Buffer buffer = make_buffer(file);
  const SearchPattern p = parse_pattern("re:v[0-9]+\\.[0-9]+");
  CHECK(p.valid());
  CHECK(p.isRegex());

  size_t hit = 0;
  CHECK(buffer.findNext(0, p, hit));
  CHECK_EQ(hit, size_t{2});
  CHECK(buffer.findNext(2, p, hit)); // Looking from just after the cursor.
  CHECK_EQ(hit, size_t{8});
  CHECK(buffer.findNext(8, p, hit));
  CHECK_EQ(hit, size_t{2});          // Wraps.

  CHECK(buffer.findPrev(8, p, hit));
  CHECK_EQ(hit, size_t{2});
  CHECK(buffer.findPrev(2, p, hit));
  CHECK_EQ(hit, size_t{8});   // Wraps the other way.
}

TEST(a_regex_that_matches_nothing_reports_a_miss) {
  TempFile file("aaaaaaaa");
  Buffer buffer = make_buffer(file);
  size_t hit = 0;
  CHECK(!buffer.findNext(0, parse_pattern("re:z+"), hit));
  CHECK(!buffer.findPrev(0, parse_pattern("re:z+"), hit));
}

// The whole-file scan reads in blocks; a match straddling a boundary is the
// case that catches an engine wired up carelessly.
TEST(a_regex_match_across_a_block_boundary_is_found) {
  std::string contents(kBlock * 2, 'x');
  const size_t at = kBlock - 4; // Straddles the first boundary.
  contents.replace(at, 8, "ABCDEFGH");

  TempFile file(contents);
  Buffer buffer = make_buffer(file);

  size_t hit = 0;
  CHECK(buffer.findNext(0, parse_pattern("re:[A-H]{8}"), hit));
  CHECK_EQ(hit, at);
  CHECK(buffer.findPrev(contents.size() - 1, parse_pattern("re:[A-H]{8}"),
                        hit));
  CHECK_EQ(hit, at);
}

TEST(a_regex_finds_the_last_match_when_searching_backwards) {
  std::string contents(kBlock + 100, '.');
  contents.replace(10, 3, "abc");
  contents.replace(kBlock + 50, 3, "abc");

  TempFile file(contents);
  Buffer buffer = make_buffer(file);

  size_t hit = 0;
  CHECK(buffer.findPrev(contents.size() - 1, parse_pattern("re:abc"), hit));
  CHECK_EQ(hit, kBlock + 50);
}

TEST(regex_anchors_refer_to_the_whole_file_not_a_block) {
  std::string contents(kBlock * 2, 'x');
  contents.replace(0, 3, "abc");

  TempFile file(contents);
  Buffer buffer = make_buffer(file);

  size_t hit = 0;
  // Matches only at offset 0, and only once -- a later block must not think
  // its own first byte is the start of the file.
  CHECK(buffer.findNext(contents.size() - 1, parse_pattern("re:^abc"), hit));
  CHECK_EQ(hit, size_t{0});
  CHECK(!buffer.findNext(0, parse_pattern("re:^xxx"), hit));
}

TEST(a_regex_end_anchor_matches_only_at_eof) {
  TempFile file("abcabc");
  Buffer buffer = make_buffer(file);

  size_t hit = 0;
  CHECK(buffer.findNext(0, parse_pattern("re:abc$"), hit));
  CHECK_EQ(hit, size_t{3});
}

TEST(regex_matches_in_window_returns_whole_ranges) {
  TempFile file("..v1.2..v3.44..");
  Buffer buffer = make_buffer(file);
  const SearchPattern p = parse_pattern("re:v[0-9]+\\.[0-9]+");

  const std::vector<ByteRange> hits = buffer.matchesInWindow(0, 15, p);
  CHECK_EQ(hits.size(), size_t{2});
  if (hits.size() == 2) {
    CHECK_EQ(hits[0].begin, size_t{2});
    CHECK_EQ(hits[0].end, size_t{6});  // "v1.2"
    CHECK_EQ(hits[1].begin, size_t{8});
    CHECK_EQ(hits[1].end, size_t{13}); // "v3.44"
  }
}

// A pattern that can match nothing must not lock the renderer up.
TEST(an_empty_regex_match_does_not_spin_the_highlighter) {
  TempFile file("abcdef");
  Buffer buffer = make_buffer(file);
  const std::vector<ByteRange> hits =
      buffer.matchesInWindow(0, 6, parse_pattern("re:x*"));
  CHECK(hits.size() <= size_t{7});
}

TEST(a_bad_regex_is_reported_rather_than_ignored) {
  const SearchPattern p = parse_pattern("re:(unclosed");
  CHECK(!p.valid());
  CHECK(!p.error.empty());
}

// Everything that worked before the `re:` prefix existed still works, and a
// literal search for the text "re:" is still possible.
TEST(the_regex_prefix_does_not_shadow_the_older_syntaxes) {
  const SearchPattern hex = parse_pattern("de ad be ef");
  CHECK(hex.valid());
  CHECK(!hex.isRegex());
  CHECK_EQ(hex.size(), size_t{4});

  const SearchPattern wild = parse_pattern("4f ?? 4f");
  CHECK(wild.valid());
  CHECK(!wild.isRegex());

  // Quoted, `re:` is three ordinary bytes.
  const SearchPattern text = parse_pattern("\"re:x\"");
  CHECK(text.valid());
  CHECK(!text.isRegex());
  CHECK_EQ(text.size(), size_t{4});
}
