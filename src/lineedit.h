#pragma once

#include <cstddef>
#include <string>

// A single line of text with a caret in it.
//
// Both prompts — `/` and `:` — were previously a bare std::string that could
// only be appended to and backspaced from, so a typo near the start of a long
// `:note 0 7 ...` cost you the whole line. Everything here is deliberately
// free of FTXUI and of the terminal: the controller translates keys into these
// calls, which makes the editing rules testable without a screen.
//
// Positions are byte indices into UTF-8 text, and every motion lands on a code
// point boundary. Nothing here validates UTF-8; malformed input still moves by
// at least one byte rather than sticking.
class LineEditor {
public:
  const std::string &text() const { return text_; }
  size_t caret() const { return caret_; }
  bool empty() const { return text_.empty(); }
  size_t size() const { return text_.size(); }

  // Replaces the contents, leaving the caret at the end — what recalling a
  // history entry or accepting a completion wants.
  void set(const std::string &text);
  void clear();

  // Moves the caret to `pos`, clamped to the text and pulled back to a code
  // point boundary.
  void setCaret(size_t pos);

  void insert(const std::string &s);

  // Each returns false when it had no effect, so a caller can distinguish
  // "backspace at an empty prompt" (which closes it) from an ordinary edit.
  bool backspace();
  bool erase(); // The Delete key: removes the code point *at* the caret.
  bool left();
  bool right();
  bool home();
  bool end();

  // Ctrl-Left / Ctrl-Right. A word is a run of letters, digits and
  // underscores, so `/usr/local/bin` is three words: the separators are
  // exactly where you want to stop when fixing a path.
  bool wordLeft();
  bool wordRight();

  // Ctrl-W, Ctrl-K, Ctrl-U.
  bool deleteWordBefore();
  bool killToEnd();
  bool killToStart();

private:
  std::string text_;
  size_t caret_ = 0;
};

// True when `c` is part of a word for the motions above.
bool is_word_byte(unsigned char c);
