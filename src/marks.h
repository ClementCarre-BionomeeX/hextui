#pragma once

#include <cstddef>
#include <map>
#include <vector>

// Vim's marks, with vim's letters: a-z each remember one offset.
class Marks {
public:
  static bool valid(char name);

  // Returns false, changing nothing, if `name` is not a mark letter.
  bool set(char name, size_t offset);
  bool get(char name, size_t &offset) const;
  void clear() { marks_.clear(); }

  // Ordered by letter, which is the order the `:marks` listing wants.
  const std::map<char, size_t> &all() const { return marks_; }

  // The letter of the first mark on `offset`, or 0 when none is. The gutter
  // asks this per row, so it stays a lookup over at most 26 entries.
  char at(size_t offset) const;

private:
  std::map<char, size_t> marks_;
};

// The jump list: where you were before each jump, so you can walk back.
//
// Follows vim rather than a browser: pushing a position that is already in the
// list moves it to the end instead of duplicating it, and pushing does not
// discard the entries ahead of the cursor.
class JumpList {
public:
  static constexpr size_t kMax = 100;

  void push(size_t offset);

  // Steps back one entry. `current` is where the cursor is now, recorded on
  // the first step back so that forward() can return to it.
  bool back(size_t current, size_t &offset);
  bool forward(size_t &offset);

  const std::vector<size_t> &entries() const { return entries_; }
  size_t position() const { return index_; }
  void clear();

private:
  std::vector<size_t> entries_;
  // Index of the entry a forward() would move towards; equal to entries_.size()
  // when the cursor is at the newest position, i.e. not walking the list.
  size_t index_ = 0;
};
