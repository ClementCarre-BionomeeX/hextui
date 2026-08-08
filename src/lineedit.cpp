#include "lineedit.h"

namespace {

// A UTF-8 continuation byte is never a boundary to stop on.
bool is_continuation(unsigned char c) { return (c & 0xC0) == 0x80; }

} // namespace

bool is_word_byte(unsigned char c) {
  if (c >= 0x80) {
    return true; // Anything non-ASCII counts as part of a word.
  }
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_';
}

void LineEditor::set(const std::string &text) {
  text_ = text;
  caret_ = text_.size();
}

void LineEditor::clear() {
  text_.clear();
  caret_ = 0;
}

void LineEditor::setCaret(size_t pos) {
  caret_ = pos > text_.size() ? text_.size() : pos;
  while (caret_ > 0 && caret_ < text_.size() &&
         is_continuation(static_cast<unsigned char>(text_[caret_]))) {
    --caret_;
  }
}

void LineEditor::insert(const std::string &s) {
  if (s.empty()) {
    return;
  }
  text_.insert(caret_, s);
  caret_ += s.size();
}

bool LineEditor::backspace() {
  if (caret_ == 0) {
    return false;
  }
  const size_t was = caret_;
  --caret_;
  while (caret_ > 0 &&
         is_continuation(static_cast<unsigned char>(text_[caret_]))) {
    --caret_;
  }
  text_.erase(caret_, was - caret_);
  return true;
}

bool LineEditor::erase() {
  if (caret_ >= text_.size()) {
    return false;
  }
  size_t next = caret_ + 1;
  while (next < text_.size() &&
         is_continuation(static_cast<unsigned char>(text_[next]))) {
    ++next;
  }
  text_.erase(caret_, next - caret_);
  return true;
}

bool LineEditor::left() {
  if (caret_ == 0) {
    return false;
  }
  --caret_;
  while (caret_ > 0 &&
         is_continuation(static_cast<unsigned char>(text_[caret_]))) {
    --caret_;
  }
  return true;
}

bool LineEditor::right() {
  if (caret_ >= text_.size()) {
    return false;
  }
  ++caret_;
  while (caret_ < text_.size() &&
         is_continuation(static_cast<unsigned char>(text_[caret_]))) {
    ++caret_;
  }
  return true;
}

bool LineEditor::home() {
  if (caret_ == 0) {
    return false;
  }
  caret_ = 0;
  return true;
}

bool LineEditor::end() {
  if (caret_ == text_.size()) {
    return false;
  }
  caret_ = text_.size();
  return true;
}

bool LineEditor::wordLeft() {
  if (caret_ == 0) {
    return false;
  }
  // Skip the separators immediately behind the caret, then the word itself,
  // which lands on the first byte of the word you were sitting after.
  while (caret_ > 0 &&
         !is_word_byte(static_cast<unsigned char>(text_[caret_ - 1]))) {
    --caret_;
  }
  while (caret_ > 0 &&
         is_word_byte(static_cast<unsigned char>(text_[caret_ - 1]))) {
    --caret_;
  }
  return true;
}

bool LineEditor::wordRight() {
  if (caret_ >= text_.size()) {
    return false;
  }
  while (caret_ < text_.size() &&
         !is_word_byte(static_cast<unsigned char>(text_[caret_]))) {
    ++caret_;
  }
  while (caret_ < text_.size() &&
         is_word_byte(static_cast<unsigned char>(text_[caret_]))) {
    ++caret_;
  }
  return true;
}

bool LineEditor::deleteWordBefore() {
  if (caret_ == 0) {
    return false;
  }
  const size_t was = caret_;
  wordLeft();
  text_.erase(caret_, was - caret_);
  return true;
}

bool LineEditor::killToEnd() {
  if (caret_ >= text_.size()) {
    return false;
  }
  text_.erase(caret_);
  return true;
}

bool LineEditor::killToStart() {
  if (caret_ == 0) {
    return false;
  }
  text_.erase(0, caret_);
  caret_ = 0;
  return true;
}
