#include "regexp.h"
#include "test_harness.h"

#include <string>

namespace {

// Searches `subject` and returns "b:e", "-" for no match, or "!" if the
// pattern did not compile. Compact enough that a case reads as one line.
std::string find(const std::string &pattern, const std::string &subject,
                 bool at_start = true, bool at_end = true) {
  const Regexp re(pattern);
  if (!re.ok()) {
    return "!";
  }
  size_t begin = 0, end = 0;
  if (!re.search(reinterpret_cast<const uint8_t *>(subject.data()),
                 subject.size(), 0, at_start, at_end, begin, end)) {
    return "-";
  }
  return std::to_string(begin) + ":" + std::to_string(end);
}

std::string matched(const std::string &pattern, const std::string &subject) {
  const Regexp re(pattern);
  if (!re.ok()) {
    return "!";
  }
  size_t begin = 0, end = 0;
  if (!re.search(reinterpret_cast<const uint8_t *>(subject.data()),
                 subject.size(), 0, true, true, begin, end)) {
    return "-";
  }
  return subject.substr(begin, end - begin);
}

} // namespace

TEST(regexp_matches_literals) {
  CHECK_EQ(find("abc", "xxabcxx"), std::string("2:5"));
  CHECK_EQ(find("abc", "xxabxx"), std::string("-"));
  CHECK_EQ(find("a", ""), std::string("-"));
}

TEST(regexp_dot_matches_any_byte_including_newline_and_nul) {
  CHECK_EQ(find("a.c", "a\nc"), std::string("0:3"));
  CHECK_EQ(matched("a.c", std::string("a\0c", 3)), std::string("a\0c", 3));
  CHECK_EQ(find("...", "ab"), std::string("-"));
}

TEST(regexp_character_classes) {
  CHECK_EQ(matched("[a-z]+", "123abc456"), std::string("abc"));
  CHECK_EQ(matched("[^a-z]+", "abc123abc"), std::string("123"));
  CHECK_EQ(matched("[abc]+", "xxcabxx"), std::string("cab"));
  // A ']' first is literal, and a '-' last is literal.
  CHECK_EQ(find("[]]", "x]y"), std::string("1:2"));
  CHECK_EQ(find("[a-]", "x-y"), std::string("1:2"));
  CHECK_EQ(find("[-a]", "x-y"), std::string("1:2"));
}

TEST(regexp_class_escapes) {
  CHECK_EQ(matched("\\d+", "abc12345def"), std::string("12345"));
  CHECK_EQ(matched("\\w+", "  hello_world  "), std::string("hello_world"));
  CHECK_EQ(matched("\\s+", "a \t b"), std::string(" \t "));
  CHECK_EQ(matched("\\D+", "123abc456"), std::string("abc"));
  CHECK_EQ(matched("\\W+", "ab..cd"), std::string(".."));
  CHECK_EQ(matched("\\S+", "  xy  "), std::string("xy"));
  // Inside a class they contribute their whole set.
  CHECK_EQ(matched("[\\d.]+", "ab1.2cd"), std::string("1.2"));
}

TEST(regexp_byte_escapes) {
  CHECK_EQ(find("a\\.b", "a.b"), std::string("0:3"));
  CHECK_EQ(find("a\\.b", "axb"), std::string("-"));
  CHECK_EQ(find("\\x41\\x42", "xxABxx"), std::string("2:4"));
  CHECK_EQ(find("\\(", "a(b"), std::string("1:2"));
  CHECK_EQ(find("a\\\\b", "a\\b"), std::string("0:3"));
  CHECK_EQ(find("\\t", "a\tb"), std::string("1:2"));
  CHECK_EQ(matched("\\x00+", std::string("a\0\0b", 4)), std::string("\0\0", 2));
}

TEST(regexp_greedy_and_lazy_differ) {
  CHECK_EQ(matched("<.*>", "<a><b>"), std::string("<a><b>"));
  CHECK_EQ(matched("<.*?>", "<a><b>"), std::string("<a>"));
  CHECK_EQ(matched("a+", "baaab"), std::string("aaa"));
  CHECK_EQ(matched("a+?", "baaab"), std::string("a"));
}

TEST(regexp_counted_repeats) {
  CHECK_EQ(matched("a{3}", "aaaa"), std::string("aaa"));
  CHECK_EQ(matched("a{2,}", "aaaaa"), std::string("aaaaa"));
  CHECK_EQ(matched("a{2,3}", "aaaaa"), std::string("aaa"));
  CHECK_EQ(matched("a{2,3}?", "aaaaa"), std::string("aa"));
  CHECK_EQ(find("a{4}", "aaa"), std::string("-"));
  // A brace that is not a count stays a literal brace.
  CHECK_EQ(find("a{x", "a{x"), std::string("0:3"));
}

// Leftmost-first, as Perl and Python do it -- not leftmost-longest.
TEST(regexp_alternation_prefers_what_was_written_first) {
  CHECK_EQ(matched("ab|abc", "abcd"), std::string("ab"));
  CHECK_EQ(matched("abc|ab", "abcd"), std::string("abc"));
  CHECK_EQ(matched("foo|foobar", "foobar"), std::string("foo"));
  CHECK_EQ(find("x(a|b|c)y", "xby"), std::string("0:3"));
}

TEST(regexp_groups_nest) {
  CHECK_EQ(matched("(ab)+c", "ababc"), std::string("ababc"));
  CHECK_EQ(matched("(a(b|c)d)+", "abdacd"), std::string("abdacd"));
  CHECK_EQ(find("(ab)?c", "c"), std::string("0:1"));
  // (?: is accepted and means the same: nothing here captures anyway.
  CHECK_EQ(matched("(?:ab)+", "ababx"), std::string("abab"));
}

// `^` and `$` are the ends of the file. There are no lines in a binary, and
// a block in the middle of one must not pretend to be either end.
TEST(regexp_anchors_are_the_ends_of_the_file) {
  CHECK_EQ(find("^abc", "abcdef"), std::string("0:3"));
  CHECK_EQ(find("^abc", "xabcdef"), std::string("-"));
  CHECK_EQ(find("abc$", "xxabc"), std::string("2:5"));
  CHECK_EQ(find("abc$", "abcxx"), std::string("-"));
  CHECK_EQ(find("^$", ""), std::string("0:0"));

  // Told it is not the start of the file, `^` cannot match.
  CHECK_EQ(find("^abc", "abcdef", /*at_start=*/false), std::string("-"));
  CHECK_EQ(find("abc$", "xxabc", true, /*at_end=*/false), std::string("-"));
}

TEST(regexp_ignore_case_flag) {
  CHECK_EQ(find("(?i)abc", "xxABCxx"), std::string("2:5"));
  CHECK_EQ(find("(?i)[a-c]+", "XXBBXX"), std::string("2:4"));
  CHECK_EQ(find("abc", "xxABCxx"), std::string("-"));
  // Only letters fold; digits and punctuation are untouched.
  CHECK_EQ(find("(?i)a1b", "A1B"), std::string("0:3"));
}

TEST(regexp_rejects_what_it_cannot_compile) {
  for (const char *bad : {"", "a**", "*a", "+a", "?a", "(a", "a)", "[a",
                          "a{3,1}", "[z-a]", "\\"}) {
    const Regexp re(bad);
    CHECK(!re.ok());
    CHECK(!re.error().empty());
  }
}

// A pattern that fails to compile never matches, rather than matching
// everything or crashing.
TEST(regexp_a_bad_pattern_matches_nothing) {
  const Regexp re("(a");
  CHECK(!re.ok());
  size_t begin = 0, end = 0;
  const std::string subject = "aaaa";
  CHECK(!re.search(reinterpret_cast<const uint8_t *>(subject.data()),
                   subject.size(), 0, true, true, begin, end));
}

TEST(regexp_search_can_start_partway_in) {
  const Regexp re("ab");
  const std::string subject = "abxxab";
  size_t begin = 0, end = 0;
  CHECK(re.search(reinterpret_cast<const uint8_t *>(subject.data()),
                  subject.size(), 1, true, true, begin, end));
  CHECK_EQ(begin, size_t{4});
}

TEST(regexp_matchesAt_is_anchored) {
  const Regexp re("ab");
  const std::string subject = "xxab";
  size_t end = 0;
  const uint8_t *data = reinterpret_cast<const uint8_t *>(subject.data());
  CHECK(!re.matchesAt(data, subject.size(), 0, true, true, end));
  CHECK(re.matchesAt(data, subject.size(), 2, true, true, end));
  CHECK_EQ(end, size_t{4});
}

// An empty match is legal and must not spin: the caller advances past it.
TEST(regexp_matches_the_empty_string) {
  CHECK_EQ(find("a*", "bbb"), std::string("0:0"));
  CHECK_EQ(find("(a|)", "b"), std::string("0:0"));
  CHECK_EQ(find("x*", ""), std::string("0:0"));
}

// A star over something that can match nothing is the classic way to hang a
// naive engine. The per-position visited set makes it a non-event.
TEST(regexp_nested_stars_terminate) {
  CHECK_EQ(find("(a*)*b", "aaab"), std::string("0:4"));
  CHECK_EQ(find("(a*)*", "aaa"), std::string("0:3"));
  CHECK_EQ(find("(a|)*b", "b"), std::string("0:1"));
}

// The whole reason this is not std::regex: these finish.
TEST(regexp_does_not_explode_on_a_catastrophic_pattern) {
  const std::string subject(20000, 'a');
  for (const char *pattern : {"a*a*a*a*a*b", "(a+)+b", "(a|a)*b", "(a*)*b"}) {
    const Regexp re(pattern);
    CHECK(re.ok());
    size_t begin = 0, end = 0;
    // No match, and -- the point -- it returns rather than running for years.
    CHECK(!re.search(reinterpret_cast<const uint8_t *>(subject.data()),
                     subject.size(), 0, true, true, begin, end));
  }
}

// Matches are capped so the block-at-a-time whole-file search has a width to
// overlap its reads by. Longer runs are reported truncated, not missed.
TEST(regexp_bounds_the_length_of_a_match) {
  const std::string subject(Regexp::kMaxMatch * 2, 'a');
  const Regexp re("a+");
  CHECK(re.ok());
  size_t begin = 0, end = 0;
  CHECK(re.search(reinterpret_cast<const uint8_t *>(subject.data()),
                  subject.size(), 0, true, true, begin, end));
  CHECK_EQ(begin, size_t{0});
  CHECK_EQ(end - begin, Regexp::kMaxMatch);
}

TEST(regexp_handles_high_bytes) {
  std::string subject;
  subject += static_cast<char>(0xC3);
  subject += static_cast<char>(0xA9);
  CHECK_EQ(find("\\xc3\\xa9", subject), std::string("0:2"));
  // A class of high bytes, and the negation of one.
  CHECK_EQ(find("[\\x80-\\xff]+", subject), std::string("0:2"));
  CHECK_EQ(find("[^\\x00-\\x7f]+", subject), std::string("0:2"));
}

// The cases the feature exists for.
TEST(regexp_pulls_strings_out_of_a_binary) {
  const std::string blob =
      std::string("\x01\x02", 2) + "https://example.com/x" +
      std::string("\x00\x00", 2) + "version 1.22.333" + std::string("\xff", 1);

  CHECK_EQ(matched("https?://[a-zA-Z0-9./]+", blob),
           std::string("https://example.com/x"));
  CHECK_EQ(matched("[0-9]+\\.[0-9]+\\.[0-9]+", blob), std::string("1.22.333"));
  CHECK_EQ(matched("[ -~]{6,}", blob), std::string("https://example.com/x"));
}
