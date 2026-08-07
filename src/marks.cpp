#include "marks.h"

#include <algorithm>

bool Marks::valid(char name) { return name >= 'a' && name <= 'z'; }

bool Marks::set(char name, size_t offset) {
  if (!valid(name)) {
    return false;
  }
  marks_[name] = offset;
  return true;
}

bool Marks::get(char name, size_t &offset) const {
  const auto it = marks_.find(name);
  if (it == marks_.end()) {
    return false;
  }
  offset = it->second;
  return true;
}

char Marks::at(size_t offset) const {
  for (const auto &entry : marks_) {
    if (entry.second == offset) {
      return entry.first;
    }
  }
  return 0;
}

void JumpList::push(size_t offset) {
  // One entry per position: jumping back to somewhere already remembered moves
  // that entry to the end rather than recording it twice.
  entries_.erase(std::remove(entries_.begin(), entries_.end(), offset),
                 entries_.end());
  entries_.push_back(offset);
  if (entries_.size() > kMax) {
    entries_.erase(entries_.begin());
  }
  index_ = entries_.size();
}

bool JumpList::back(size_t current, size_t &offset) {
  if (index_ == 0) {
    return false;
  }

  // The first step back has to record where it is leaving from, or forward()
  // would have nowhere to return to.
  if (index_ == entries_.size()) {
    entries_.push_back(current);
  }

  --index_;
  offset = entries_[index_];
  return true;
}

bool JumpList::forward(size_t &offset) {
  if (index_ + 1 >= entries_.size()) {
    return false;
  }
  ++index_;
  offset = entries_[index_];
  return true;
}

void JumpList::clear() {
  entries_.clear();
  index_ = 0;
}
