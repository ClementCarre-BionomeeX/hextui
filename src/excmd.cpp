#include "excmd.h"

#include <cctype>
#include <cerrno>
#include <cstdlib>

namespace {

std::string trim(const std::string &input) {
  size_t begin = 0;
  size_t end = input.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(input[begin])))
    ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(input[end - 1])))
    --end;
  return input.substr(begin, end - begin);
}

ExCommand error(const std::string &message) {
  ExCommand cmd;
  cmd.kind = ExKind::Error;
  cmd.error = message;
  return cmd;
}

bool all_digits(const std::string &s, int base) {
  if (s.empty()) {
    return false;
  }
  for (char c : s) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (base == 16 ? !std::isxdigit(u) : !std::isdigit(u)) {
      return false;
    }
  }
  return true;
}

// Accepts 120, 0x1f4 and 1f4h. Returns false when the text is not a number at
// all, so the caller can fall through to the word commands.
bool parse_offset(const std::string &text, size_t &out) {
  std::string body = text;
  int base = 10;

  if (body.size() > 2 && (body.compare(0, 2, "0x") == 0 ||
                          body.compare(0, 2, "0X") == 0)) {
    body = body.substr(2);
    base = 16;
  } else if (body.size() > 1 && (body.back() == 'h' || body.back() == 'H')) {
    body = body.substr(0, body.size() - 1);
    base = 16;
  }

  if (!all_digits(body, base)) {
    return false;
  }

  errno = 0;
  char *end = nullptr;
  const unsigned long long value = std::strtoull(body.c_str(), &end, base);
  if (errno != 0 || end == body.c_str() || *end != '\0') {
    return false;
  }
  out = static_cast<size_t>(value);
  return true;
}

} // namespace

ExCommand parse_ex(const std::string &input) {
  const std::string line = trim(input);
  if (line.empty()) {
    return error("empty command");
  }

  if (line == "$") {
    ExCommand cmd;
    cmd.kind = ExKind::GotoEnd;
    return cmd;
  }

  // A bare number is a jump; this is the common case, so it goes first.
  size_t offset = 0;
  if (parse_offset(line, offset)) {
    ExCommand cmd;
    cmd.kind = ExKind::Goto;
    cmd.offset = offset;
    return cmd;
  }

  // Split the verb from its argument.
  const size_t space = line.find(' ');
  const std::string verb = line.substr(0, space);
  const std::string rest =
      (space == std::string::npos) ? "" : trim(line.substr(space + 1));

  if (verb == "q" || verb == "quit") {
    ExCommand cmd;
    cmd.kind = ExKind::Quit;
    return cmd;
  }

  if (verb == "h" || verb == "help") {
    ExCommand cmd;
    cmd.kind = ExKind::Help;
    return cmd;
  }

  if (verb == "w" || verb == "write") {
    if (rest.empty()) {
      return error("write needs a file name");
    }
    ExCommand cmd;
    cmd.kind = ExKind::Write;
    cmd.argument = rest;
    return cmd;
  }

  if (verb == "copy" || verb == "y" || verb == "yank") {
    ExCommand cmd;
    cmd.kind = ExKind::Copy;
    cmd.argument = rest; // Empty means "the format already selected".
    return cmd;
  }

  if (verb == "diff") {
    ExCommand cmd;
    cmd.kind = ExKind::Diff;
    cmd.argument = rest; // Empty closes the comparison.
    return cmd;
  }

  if (verb == "hash" || verb == "sum") {
    ExCommand cmd;
    cmd.kind = ExKind::Hash;
    return cmd;
  }

  if (verb == "note") {
    if (rest.empty()) {
      return error("note needs some text");
    }
    ExCommand cmd;
    cmd.kind = ExKind::Note;
    cmd.argument = rest;
    return cmd;
  }

  if (verb == "delnote") {
    ExCommand cmd;
    cmd.kind = ExKind::DelNote;
    return cmd;
  }

  if (verb == "verify") {
    ExCommand cmd;
    cmd.kind = ExKind::Verify;
    // Empty means the checksums the file declares about itself. Anything
    // else is a digest, or `sums <file>`, to check it against a claim made
    // somewhere else.
    cmd.argument = rest;
    return cmd;
  }

  // The screen, not the bytes: `:w` and `:copy` are the byte paths.
  if (verb == "export" || verb == "snapshot") {
    if (rest.empty()) {
      return error("export needs a file name, ending .html or .svg");
    }
    ExCommand cmd;
    cmd.kind = ExKind::Snapshot;
    cmd.argument = rest;
    return cmd;
  }

  if (verb == "ksy") {
    if (rest.empty()) {
      return error("ksy needs a .ksy file name");
    }
    ExCommand cmd;
    cmd.kind = ExKind::Ksy;
    cmd.argument = rest;
    return cmd;
  }

  // One overlay lists both, so the two names lead to the same place.
  if (verb == "marks" || verb == "notes") {
    ExCommand cmd;
    cmd.kind = ExKind::Marks;
    return cmd;
  }

  if (verb == "set") {
    const size_t equals = rest.find('=');
    if (rest.empty() || equals == std::string::npos) {
      return error("set needs option=value");
    }
    ExCommand cmd;
    cmd.kind = ExKind::Set;
    cmd.name = trim(rest.substr(0, equals));
    cmd.value = trim(rest.substr(equals + 1));
    if (cmd.name.empty() || cmd.value.empty()) {
      return error("set needs option=value");
    }
    return cmd;
  }

  return error("unknown command: " + verb);
}

const std::vector<ExVerb> &ex_verbs() {
  // Sorted, so completion offers them in a predictable order.
  static const std::vector<ExVerb> verbs = {
      {"copy", false},   {"delnote", false}, {"diff", true},
      {"export", true},  {"h", false},       {"hash", false},
      {"help", false},   {"ksy", true},      {"marks", false},
      {"note", false},   {"notes", false},   {"q", false},
      {"quit", false},   {"set", false},     {"snapshot", true},
      {"sum", false},    {"verify", true},   {"w", true},
      {"write", true},   {"y", false},       {"yank", false},
  };
  return verbs;
}
