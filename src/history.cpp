#include "history.h"

#include <algorithm>

void History::add(const std::string &line) {
  stopBrowsing();
  if (line.empty()) {
    return;
  }

  // Already the newest: nothing to do, and in particular nothing to move.
  if (!entries_.empty() && entries_.back() == line) {
    return;
  }

  entries_.erase(std::remove(entries_.begin(), entries_.end(), line),
                 entries_.end());
  entries_.push_back(line);

  if (entries_.size() > limit_) {
    entries_.erase(entries_.begin(),
                   entries_.begin() +
                       static_cast<long>(entries_.size() - limit_));
  }
}

void History::replace(const std::vector<std::string> &entries) {
  stopBrowsing();
  entries_.clear();
  for (const std::string &entry : entries) {
    add(entry); // Applies the de-duplication and the limit in one place.
  }
}

bool History::previous(const std::string &pending, std::string &out) {
  if (entries_.empty()) {
    return false;
  }

  if (!browsing_) {
    browsing_ = true;
    pending_ = pending;
    index_ = entries_.size() - 1;
    out = entries_[index_];
    return true;
  }

  if (index_ == 0) {
    return false; // Already at the oldest.
  }
  --index_;
  out = entries_[index_];
  return true;
}

bool History::next(std::string &out) {
  if (!browsing_) {
    return false;
  }

  if (index_ + 1 < entries_.size()) {
    ++index_;
    out = entries_[index_];
    return true;
  }

  // Past the newest entry is the line that was being typed when we started.
  out = pending_;
  browsing_ = false;
  pending_.clear();
  return true;
}

void History::stopBrowsing() {
  browsing_ = false;
  pending_.clear();
  index_ = 0;
}
