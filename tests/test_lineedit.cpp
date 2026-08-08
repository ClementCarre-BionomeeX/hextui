#include "lineedit.h"
#include "test_harness.h"

#include <string>

namespace {

// Builds an editor with the caret at a named position, so the cases below read
// as "text, caret here" rather than as a pile of setCaret calls.
LineEditor at(const std::string &text, size_t caret) {
  LineEditor line;
  line.set(text);
  line.setCaret(caret);
  return line;
}

} // namespace

TEST(lineedit_inserts_at_the_caret) {
  LineEditor line = at("ac", 1);
  line.insert("b");
  CHECK_EQ(line.text(), std::string("abc"));
  CHECK_EQ(line.caret(), size_t{2});
}

TEST(lineedit_set_puts_the_caret_at_the_end) {
  LineEditor line;
  line.set("hello");
  CHECK_EQ(line.caret(), size_t{5});
  line.clear();
  CHECK_EQ(line.caret(), size_t{0});
  CHECK(line.empty());
}

TEST(lineedit_backspace_and_delete_are_opposites) {
  LineEditor line = at("abc", 2);
  CHECK(line.backspace());
  CHECK_EQ(line.text(), std::string("ac"));
  CHECK_EQ(line.caret(), size_t{1});

  CHECK(line.erase());
  CHECK_EQ(line.text(), std::string("a"));
  CHECK_EQ(line.caret(), size_t{1});

  // Nothing left in either direction.
  CHECK(!line.erase());
  CHECK(line.backspace());
  CHECK(!line.backspace());
  CHECK(line.empty());
}

// The caller distinguishes "backspace deleted something" from "backspace at an
// empty prompt", which is what closes the prompt.
TEST(lineedit_reports_when_nothing_happened) {
  LineEditor line;
  CHECK(!line.backspace());
  CHECK(!line.left());
  CHECK(!line.right());
  CHECK(!line.home());
  CHECK(!line.end());
  CHECK(!line.wordLeft());
  CHECK(!line.wordRight());
  CHECK(!line.killToEnd());
  CHECK(!line.killToStart());
  CHECK(!line.deleteWordBefore());
}

TEST(lineedit_moves_over_whole_code_points) {
  // "héllo": the é is two bytes, so left from index 3 must land on 1, not 2.
  LineEditor line = at("h\xc3\xa9llo", 3);
  CHECK(line.left());
  CHECK_EQ(line.caret(), size_t{1});
  CHECK(line.right());
  CHECK_EQ(line.caret(), size_t{3});
}

TEST(lineedit_backspace_removes_a_whole_code_point) {
  LineEditor line;
  line.set("h\xc3\xa9"); // "hé"
  CHECK(line.backspace());
  CHECK_EQ(line.text(), std::string("h"));
}

TEST(lineedit_delete_removes_a_whole_code_point) {
  LineEditor line = at("h\xc3\xa9llo", 1);
  CHECK(line.erase());
  CHECK_EQ(line.text(), std::string("hllo"));
  CHECK_EQ(line.caret(), size_t{1});
}

// A caret set into the middle of a multi-byte character is pulled back to its
// start; leaving it there would let backspace cut the character in half.
TEST(lineedit_setCaret_lands_on_a_boundary) {
  LineEditor line = at("h\xc3\xa9llo", 2);
  CHECK_EQ(line.caret(), size_t{1});

  LineEditor past = at("abc", 99);
  CHECK_EQ(past.caret(), size_t{3});
}

TEST(lineedit_home_and_end) {
  LineEditor line = at("abc", 1);
  CHECK(line.home());
  CHECK_EQ(line.caret(), size_t{0});
  CHECK(line.end());
  CHECK_EQ(line.caret(), size_t{3});
}

// Path separators are word boundaries: fixing the middle of a path is the
// reason this motion exists.
TEST(lineedit_word_motion_treats_a_path_as_words) {
  LineEditor line;
  line.set("w /usr/local/bin");
  CHECK_EQ(line.caret(), size_t{16});

  line.wordLeft();
  CHECK_EQ(line.text().substr(line.caret()), std::string("bin"));
  line.wordLeft();
  CHECK_EQ(line.text().substr(line.caret()), std::string("local/bin"));
  line.wordLeft();
  CHECK_EQ(line.text().substr(line.caret()), std::string("usr/local/bin"));
  line.wordLeft();
  CHECK_EQ(line.caret(), size_t{0});
  CHECK(!line.wordLeft());
}

TEST(lineedit_word_right_stops_at_the_end_of_each_word) {
  LineEditor line = at("w /usr/local/bin", 0);
  line.wordRight();
  CHECK_EQ(line.caret(), size_t{1}); // end of "w"
  line.wordRight();
  CHECK_EQ(line.text().substr(line.caret()), std::string("/local/bin"));
  line.wordRight();
  CHECK_EQ(line.text().substr(line.caret()), std::string("/bin"));
  line.wordRight();
  CHECK_EQ(line.caret(), line.text().size());
  CHECK(!line.wordRight());
}

TEST(lineedit_deletes_a_word_before_the_caret) {
  LineEditor line;
  line.set("note 0 7 PNG signature");
  CHECK(line.deleteWordBefore());
  CHECK_EQ(line.text(), std::string("note 0 7 PNG "));
  CHECK_EQ(line.caret(), line.text().size());
}

TEST(lineedit_kills_to_each_end) {
  LineEditor line = at("hello world", 5);
  CHECK(line.killToEnd());
  CHECK_EQ(line.text(), std::string("hello"));

  LineEditor other = at("hello world", 6);
  CHECK(other.killToStart());
  CHECK_EQ(other.text(), std::string("world"));
  CHECK_EQ(other.caret(), size_t{0});
}

// The bug the whole class exists to fix: correcting the start of a long line
// without retyping the rest of it.
TEST(lineedit_can_fix_a_typo_at_the_start_of_a_long_line) {
  LineEditor line;
  line.set(":note 0 7 PNG signature");
  line.setCaret(0);
  CHECK(line.erase()); // Drop the stray colon.
  CHECK_EQ(line.text(), std::string("note 0 7 PNG signature"));
  CHECK_EQ(line.caret(), size_t{0});
}

TEST(is_word_byte_covers_ascii_and_utf8) {
  CHECK(is_word_byte('a'));
  CHECK(is_word_byte('Z'));
  CHECK(is_word_byte('0'));
  CHECK(is_word_byte('_'));
  CHECK(!is_word_byte('/'));
  CHECK(!is_word_byte(' '));
  CHECK(!is_word_byte('.'));
  CHECK(!is_word_byte('-'));
  // Non-ASCII is part of a word, so accented filenames are one word.
  CHECK(is_word_byte(0xC3));
  CHECK(is_word_byte(0xA9));
}
