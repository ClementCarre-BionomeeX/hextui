#include "complete.h"

#include "excmd.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>

namespace {

bool is_space(char c) {
  return std::isspace(static_cast<unsigned char>(c)) != 0;
}

// Start of the whitespace-delimited word that ends at `caret`.
size_t word_begin(const std::string &line, size_t caret) {
  size_t begin = caret;
  while (begin > 0 && !is_space(line[begin - 1])) {
    --begin;
  }
  return begin;
}

// Index of the first word on the line, and where it ends. Used to decide
// whether the caret is in the verb or in its argument.
std::string first_word(const std::string &line) {
  size_t begin = 0;
  while (begin < line.size() && is_space(line[begin])) {
    ++begin;
  }
  size_t end = begin;
  while (end < line.size() && !is_space(line[end])) {
    ++end;
  }
  return line.substr(begin, end - begin);
}

std::string home_directory() {
  if (const char *home = std::getenv("HOME")) {
    if (*home != '\0') {
      return home;
    }
  }
  return "";
}

} // namespace

std::string common_prefix(const std::vector<std::string> &values) {
  if (values.empty()) {
    return "";
  }
  std::string prefix = values.front();
  for (const std::string &value : values) {
    size_t i = 0;
    while (i < prefix.size() && i < value.size() && prefix[i] == value[i]) {
      ++i;
    }
    prefix.resize(i);
    if (prefix.empty()) {
      break;
    }
  }
  return prefix;
}

std::vector<std::string> complete_path(const std::string &prefix) {
  // Expand a leading ~ before listing, but complete in the form the user was
  // typing: a match must be something they could have typed themselves, or
  // accepting it would silently rewrite their line into an absolute path.
  const std::string home = home_directory();
  const bool tilde = !home.empty() && !prefix.empty() && prefix[0] == '~' &&
                     (prefix.size() == 1 || prefix[1] == '/');

  // A bare `~` means the home directory's contents, not a file called
  // `ccarre` in `/home`.
  std::string typed = prefix;
  if (tilde && typed == "~") {
    typed = "~/";
  }
  const std::string expanded = tilde ? home + typed.substr(1) : typed;

  // `typed` and `expanded` differ only before the first slash, so the split
  // point is the same in both and only the echoed part changes.
  const size_t slash = typed.find_last_of('/');
  const std::string echo =
      slash == std::string::npos ? "" : typed.substr(0, slash + 1);
  const std::string partial =
      slash == std::string::npos ? typed : typed.substr(slash + 1);
  const std::string directory =
      slash == std::string::npos
          ? "."
          : expanded.substr(0, expanded.find_last_of('/') + 1);

  std::vector<std::string> matches;
  std::error_code code;
  std::filesystem::directory_iterator it(directory, code);
  if (code) {
    return matches; // Unreadable or absent: no candidates, not an error.
  }

  for (const auto &entry : it) {
    const std::string name = entry.path().filename().string();
    if (name.size() < partial.size() ||
        name.compare(0, partial.size(), partial) != 0) {
      continue;
    }
    // A dotfile only shows up once you have typed the dot, as in a shell.
    if (partial.empty() && !name.empty() && name[0] == '.') {
      continue;
    }

    std::error_code dir_code;
    const bool is_directory = entry.is_directory(dir_code);
    matches.push_back(echo + name + (is_directory && !dir_code ? "/" : ""));

    // A prompt is not a file manager. Stopping here keeps Tab instant in a
    // directory with a hundred thousand entries.
    if (matches.size() >= 200) {
      break;
    }
  }

  std::sort(matches.begin(), matches.end());
  return matches;
}

Completion complete_command(const std::string &line, size_t caret) {
  Completion result;
  if (caret > line.size()) {
    caret = line.size();
  }

  result.begin = word_begin(line, caret);
  result.end = caret;
  const std::string partial = line.substr(result.begin, caret - result.begin);

  // Is the caret in the first word? It is exactly when everything before the
  // word we are completing is whitespace — which also covers the empty line,
  // where npos compares greater than any position.
  const std::string verb = first_word(line);
  const bool in_verb = line.find_first_not_of(" \t") >= result.begin;

  if (in_verb) {
    for (const ExVerb &entry : ex_verbs()) {
      const std::string name = entry.name;
      if (name.size() >= partial.size() &&
          name.compare(0, partial.size(), partial) == 0) {
        result.matches.push_back(name);
      }
    }
  } else if (!verb.empty()) {
    // Only the commands that take a path get file completion. Offering the
    // filesystem after `:set` would be noise.
    bool takes_path = false;
    for (const ExVerb &entry : ex_verbs()) {
      if (verb == entry.name) {
        takes_path = entry.takes_path;
        break;
      }
    }
    // `:verify` takes a digest first and a file only after `sums`, so it is
    // the one verb where the position matters. Offering the filesystem where
    // a digest belongs would be noise rather than help.
    if (verb == "verify") {
      const std::string before = line.substr(0, result.begin);
      const size_t last = before.find_last_not_of(" \t");
      const std::string previous =
          last == std::string::npos
              ? ""
              : before.substr(before.find_last_of(" \t", last) + 1,
                              std::string::npos);
      takes_path = previous.compare(0, 4, "sums") == 0 ||
                   previous.compare(0, 8, "manifest") == 0;
    }

    if (takes_path) {
      result.matches = complete_path(partial);
    }
  }

  result.insertion = common_prefix(result.matches);
  return result;
}
