#include "history.h"
#include "test_harness.h"

#include <string>
#include <vector>

TEST(history_remembers_in_order) {
  History history;
  history.add("de ad");
  history.add("be ef");

  std::string out;
  CHECK(history.previous("", out));
  CHECK_EQ(out, std::string("be ef")); // Newest first.
  CHECK(history.previous("", out));
  CHECK_EQ(out, std::string("de ad"));
  CHECK(!history.previous("", out)); // Nothing older.
  CHECK_EQ(out, std::string("de ad")); // Left untouched on failure.
}

TEST(history_ignores_empty_lines) {
  History history;
  history.add("");
  CHECK(history.empty());

  std::string out;
  CHECK(!history.previous("", out));
}

TEST(history_moves_a_repeat_to_the_newest_slot) {
  History history;
  history.add("a");
  history.add("b");
  history.add("a"); // Already known, but now the most recent.

  CHECK_EQ(history.size(), size_t{2});
  std::string out;
  history.previous("", out);
  CHECK_EQ(out, std::string("a"));
  history.previous("", out);
  CHECK_EQ(out, std::string("b"));
}

// Re-adding what is already newest must not shuffle anything.
TEST(history_does_not_duplicate_the_newest) {
  History history;
  history.add("a");
  history.add("a");
  CHECK_EQ(history.size(), size_t{1});
}

TEST(history_drops_the_oldest_past_the_limit) {
  History history(3);
  history.add("1");
  history.add("2");
  history.add("3");
  history.add("4");

  CHECK_EQ(history.size(), size_t{3});
  CHECK_EQ(history.entries().front(), std::string("2"));
  CHECK_EQ(history.entries().back(), std::string("4"));
}

// The reason Up is safe to press: whatever you were typing comes back.
TEST(history_returns_the_half_typed_line) {
  History history;
  history.add("old");

  std::string out;
  CHECK(history.previous("half typed", out));
  CHECK_EQ(out, std::string("old"));
  CHECK(history.browsing());

  CHECK(history.next(out));
  CHECK_EQ(out, std::string("half typed"));
  CHECK(!history.browsing());

  // Down again at the bottom does nothing.
  CHECK(!history.next(out));
}

TEST(history_walks_both_ways_through_the_middle) {
  History history;
  history.add("one");
  history.add("two");
  history.add("three");

  std::string out;
  history.previous("", out);
  CHECK_EQ(out, std::string("three"));
  history.previous("", out);
  CHECK_EQ(out, std::string("two"));
  history.previous("", out);
  CHECK_EQ(out, std::string("one"));

  history.next(out);
  CHECK_EQ(out, std::string("two"));
  history.next(out);
  CHECK_EQ(out, std::string("three"));
  history.next(out);
  CHECK_EQ(out, std::string("")); // Back to the empty pending line.
}

TEST(history_next_does_nothing_before_browsing_starts) {
  History history;
  history.add("a");
  std::string out = "untouched";
  CHECK(!history.next(out));
  CHECK_EQ(out, std::string("untouched"));
}

// Typing after recalling abandons the position, so the next Up starts over
// from the newest rather than continuing down the list.
TEST(history_restarts_after_stop_browsing) {
  History history;
  history.add("one");
  history.add("two");

  std::string out;
  history.previous("", out);
  CHECK_EQ(out, std::string("two"));
  history.stopBrowsing();
  history.previous("", out);
  CHECK_EQ(out, std::string("two"));
}

TEST(history_adding_while_browsing_resets_the_position) {
  History history;
  history.add("one");
  std::string out;
  history.previous("", out);
  CHECK(history.browsing());
  history.add("two");
  CHECK(!history.browsing());
}

TEST(history_replace_applies_the_limit_and_dedupes) {
  History history(2);
  history.replace({"a", "b", "a", "c"});

  // "a" moved to newest and then fell off behind "b" and "c".
  CHECK_EQ(history.size(), size_t{2});
  CHECK_EQ(history.entries()[0], std::string("a"));
  CHECK_EQ(history.entries()[1], std::string("c"));
}

TEST(history_replace_clears_what_was_there) {
  History history;
  history.add("gone");
  history.replace({"kept"});
  CHECK_EQ(history.size(), size_t{1});
  CHECK_EQ(history.entries()[0], std::string("kept"));
}
