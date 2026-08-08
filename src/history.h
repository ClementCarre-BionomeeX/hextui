#pragma once

#include <cstddef>
#include <string>
#include <vector>

// What you typed at a prompt before, walked with Up and Down.
//
// Bounded and de-duplicated: retyping the same magic number moves it to the
// front rather than adding a second copy, because the reason you are pressing
// Up is that you want the thing you use often, not a transcript.
//
// Browsing keeps the half-typed line safe. Pressing Up with `dead` in the
// prompt and then Down again gives you `dead` back, which is what every shell
// does and what makes Up safe to press speculatively.
class History {
public:
  explicit History(size_t limit = 64) : limit_(limit == 0 ? 1 : limit) {}

  // Empty lines are not remembered. An entry equal to the newest one is not
  // duplicated.
  void add(const std::string &line);

  const std::vector<std::string> &entries() const { return entries_; }
  bool empty() const { return entries_.empty(); }
  size_t size() const { return entries_.size(); }

  // Replaces the contents, newest last, applying the same limit. For loading
  // from the sidecar.
  void replace(const std::vector<std::string> &entries);

  // Walking. `pending` is the line currently in the prompt; it is remembered
  // on the first step back and returned by the last step forward.
  //
  // Both return false when there is nowhere further to go, leaving `out`
  // untouched, so the caller can leave the prompt exactly as it was.
  bool previous(const std::string &pending, std::string &out);
  bool next(std::string &out);

  // Called when the prompt closes or the line is edited: the next Up starts
  // again from the newest entry.
  void stopBrowsing();
  bool browsing() const { return browsing_; }

private:
  std::vector<std::string> entries_; // Oldest first, newest last.
  size_t limit_;

  // Index into `entries_` of the entry on display. Only meaningful while
  // `browsing_`.
  size_t index_ = 0;
  bool browsing_ = false;
  std::string pending_;
};
