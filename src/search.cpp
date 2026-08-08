#include "search.h"

#include <cctype>

namespace {

bool is_hex_digit(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
         (c >= 'A' && c <= 'F');
}

int hex_value(char c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  return c - 'A' + 10;
}

// Strips whitespace from both ends.
std::string trim(const std::string &input) {
  size_t begin = 0;
  size_t end = input.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(input[begin])))
    ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(input[end - 1])))
    --end;
  return input.substr(begin, end - begin);
}

SearchPattern parse_text(const std::string &input) {
  SearchPattern pattern;

  // Require the closing quote, so a half-typed query is an error rather than a
  // silently different search.
  if (input.size() < 2 || input.back() != '"') {
    pattern.error = "unterminated quote";
    return pattern;
  }

  const std::string text = input.substr(1, input.size() - 2);
  if (text.empty()) {
    pattern.error = "empty pattern";
    return pattern;
  }

  for (char c : text) {
    pattern.bytes.push_back(static_cast<uint8_t>(c));
    pattern.wildcard.push_back(false);
  }
  pattern.display = "\"" + text + "\"";
  return pattern;
}

SearchPattern parse_hex(const std::string &input) {
  SearchPattern pattern;
  std::string display;

  size_t i = 0;
  while (i < input.size()) {
    if (std::isspace(static_cast<unsigned char>(input[i]))) {
      ++i;
      continue;
    }

    if (input[i] == '?') {
      if (i + 1 >= input.size() || input[i + 1] != '?') {
        pattern.error = "wildcards are written ??";
        return pattern;
      }
      pattern.bytes.push_back(0);
      pattern.wildcard.push_back(true);
      display += display.empty() ? "??" : " ??";
      i += 2;
      continue;
    }

    if (!is_hex_digit(input[i])) {
      pattern.error = std::string("not a hex digit: '") + input[i] + "'";
      return pattern;
    }
    if (i + 1 >= input.size() || !is_hex_digit(input[i + 1])) {
      pattern.error = "hex bytes need two digits";
      return pattern;
    }

    const int value = hex_value(input[i]) * 16 + hex_value(input[i + 1]);
    pattern.bytes.push_back(static_cast<uint8_t>(value));
    pattern.wildcard.push_back(false);

    const char pair[3] = {input[i], input[i + 1], '\0'};
    display += display.empty() ? pair : (" " + std::string(pair));
    i += 2;
  }

  if (pattern.bytes.empty()) {
    pattern.error = "empty pattern";
    return pattern;
  }
  pattern.display = display;
  return pattern;
}

} // namespace

bool SearchPattern::matches_at(const uint8_t *data) const {
  for (size_t i = 0; i < bytes.size(); ++i) {
    if (!wildcard[i] && data[i] != bytes[i]) {
      return false;
    }
  }
  return true;
}

SearchPattern parse_pattern(const std::string &input) {
  const std::string trimmed = trim(input);
  if (trimmed.empty()) {
    SearchPattern pattern;
    pattern.error = "empty pattern";
    return pattern;
  }

  // `re:` and not a bare regex, because `de ad` and `[0-9a-f]+` would
  // otherwise be ambiguous in a viewer whose first language is hex. The
  // prefix keeps every pattern that worked before working unchanged.
  if (trimmed.compare(0, 3, "re:") == 0) {
    // Only the prefix is trimmed: trailing whitespace can be part of a
    // regex, and a leading space after `re:` is the user's business.
    const std::string source = input.substr(input.find("re:") + 3);
    SearchPattern pattern;
    auto compiled = std::make_shared<const Regexp>(source);
    if (!compiled->ok()) {
      pattern.error = compiled->error();
      return pattern;
    }
    pattern.regex = std::move(compiled);
    pattern.display = "re:" + source;
    return pattern;
  }

  if (trimmed.front() == '"') {
    return parse_text(trimmed);
  }
  return parse_hex(trimmed);
}
