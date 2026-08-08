#pragma once

#include <cstddef>
#include <string>
#include <vector>

// Tab completion for the `:` prompt.
//
// Three commands take a path — `:w`, `:diff` and `:ksy` — and until now they
// made you type it perfectly, first time. Everywhere else the word being typed
// is a command name, and those come from the same table `parse_ex` matches on.
struct Completion {
  // Every candidate, sorted, as the full word it would become. Empty when
  // nothing matched.
  std::vector<std::string> matches;

  // The longest prefix shared by every match. This is what gets inserted:
  // with one match it is the whole answer, and with several it advances as
  // far as is unambiguous, which is what a shell does.
  std::string insertion;

  // The half-typed word, as a byte range in the line. Replaced by `insertion`.
  size_t begin = 0;
  size_t end = 0;

  bool empty() const { return matches.empty(); }
  // True when the caller should show the candidates: more than one, and the
  // insertion adds nothing further.
  bool ambiguous() const { return matches.size() > 1; }
};

// Completes the word ending at `caret`. Never throws and never blocks on
// anything but a directory listing; an unreadable directory yields no matches
// rather than an error.
Completion complete_command(const std::string &line, size_t caret);

// Exposed for testing, and used by the above. `prefix` is a partial path;
// `~` and `~/` expand against HOME. Directories come back with a trailing "/"
// so a second Tab descends into them.
std::vector<std::string> complete_path(const std::string &prefix);

// Longest common prefix of `values`. "" when they share nothing or the list is
// empty.
std::string common_prefix(const std::vector<std::string> &values);
