#include "yaml.h"

#include <cctype>
#include <stdexcept>

const YamlNode *YamlNode::find(const std::string &name) const {
  if (kind != Kind::Map) {
    return nullptr;
  }
  for (const YamlNode &entry : entries) {
    if (entry.key == name) {
      return &entry;
    }
  }
  return nullptr;
}

std::string YamlNode::text(const std::string &name,
                           const std::string &fallback) const {
  const YamlNode *node = find(name);
  if (node == nullptr || !node->isScalar()) {
    return fallback;
  }
  return node->scalar;
}

namespace {

struct Line {
  size_t indent = 0;
  std::string content; // Comment stripped, trailing space trimmed.
  size_t number = 0;   // 1-based, for error messages.
};

std::string trim_right(const std::string &text) {
  size_t end = text.size();
  while (end > 0 && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
    --end;
  }
  return text.substr(0, end);
}

std::string trim(const std::string &text) {
  size_t begin = 0;
  while (begin < text.size() &&
         std::isspace(static_cast<unsigned char>(text[begin]))) {
    ++begin;
  }
  return trim_right(text.substr(begin));
}

// Removes a trailing comment, respecting quotes: a '#' inside 'GIF8#a' is data.
std::string strip_comment(const std::string &text) {
  bool in_single = false, in_double = false;
  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '\'' && !in_double) {
      in_single = !in_single;
    } else if (c == '"' && !in_single) {
      in_double = !in_double;
    } else if (c == '#' && !in_single && !in_double) {
      // A '#' only starts a comment at the start of a line or after a space.
      if (i == 0 || std::isspace(static_cast<unsigned char>(text[i - 1]))) {
        return text.substr(0, i);
      }
    }
  }
  return text;
}

// Unquotes a scalar and resolves the escapes .ksy files actually use.
std::string unquote(const std::string &text) {
  if (text.size() >= 2 && text.front() == '\'' && text.back() == '\'') {
    // Single quotes are literal; '' is an escaped quote.
    std::string out;
    const std::string body = text.substr(1, text.size() - 2);
    for (size_t i = 0; i < body.size(); ++i) {
      if (body[i] == '\'' && i + 1 < body.size() && body[i + 1] == '\'') {
        out += '\'';
        ++i;
      } else {
        out += body[i];
      }
    }
    return out;
  }

  if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
    std::string out;
    const std::string body = text.substr(1, text.size() - 2);
    for (size_t i = 0; i < body.size(); ++i) {
      if (body[i] != '\\' || i + 1 >= body.size()) {
        out += body[i];
        continue;
      }
      const char escape = body[++i];
      switch (escape) {
      case 'n': out += '\n'; break;
      case 't': out += '\t'; break;
      case 'r': out += '\r'; break;
      case '0': out += '\0'; break;
      case '\\': out += '\\'; break;
      case '"': out += '"'; break;
      case 'x': {
        // \xNN, the way .ksy writes a raw byte.
        if (i + 2 < body.size()) {
          const std::string digits = body.substr(i + 1, 2);
          try {
            out += static_cast<char>(std::stoi(digits, nullptr, 16));
            i += 2;
          } catch (const std::exception &) {
            out += 'x';
          }
        }
        break;
      }
      default:
        out += escape;
        break;
      }
    }
    return out;
  }

  return text;
}

// Splits a flow collection body on commas at depth zero, so nested brackets
// and quoted commas survive.
std::vector<std::string> split_flow(const std::string &body) {
  std::vector<std::string> parts;
  int depth = 0;
  bool in_single = false, in_double = false;
  std::string current;

  for (const char c : body) {
    if (c == '\'' && !in_double) {
      in_single = !in_single;
    } else if (c == '"' && !in_single) {
      in_double = !in_double;
    }

    if (!in_single && !in_double) {
      if (c == '[' || c == '{') {
        ++depth;
      } else if (c == ']' || c == '}') {
        --depth;
      } else if (c == ',' && depth == 0) {
        parts.push_back(trim(current));
        current.clear();
        continue;
      }
    }
    current += c;
  }

  const std::string last = trim(current);
  if (!last.empty()) {
    parts.push_back(last);
  }
  return parts;
}

// Finds the ':' that separates a key from its value, ignoring quoted text and
// anything inside a flow collection.
size_t find_key_separator(const std::string &text) {
  int depth = 0;
  bool in_single = false, in_double = false;

  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '\'' && !in_double) {
      in_single = !in_single;
    } else if (c == '"' && !in_single) {
      in_double = !in_double;
    } else if (!in_single && !in_double) {
      if (c == '[' || c == '{') {
        ++depth;
      } else if (c == ']' || c == '}') {
        --depth;
      } else if (c == ':' && depth == 0) {
        // A key ends at ": " or at a ':' terminating the line.
        if (i + 1 == text.size() ||
            std::isspace(static_cast<unsigned char>(text[i + 1]))) {
          return i;
        }
      }
    }
  }
  return std::string::npos;
}

// A map entry is the value node with its key attached, which is what lets the
// entries live in a plain vector of nodes.
YamlNode as_entry(std::string key, YamlNode value) {
  value.key = std::move(key);
  return value;
}

class Parser {
public:
  Parser(std::vector<Line> lines) : lines_(std::move(lines)) {}

  // Parses the block starting at `index_`, whose entries are indented to
  // exactly `indent`. Advances `index_` past it.
  YamlNode parseBlock(size_t indent) {
    if (index_ >= lines_.size()) {
      return YamlNode{};
    }
    if (lines_[index_].content.rfind("- ", 0) == 0 ||
        lines_[index_].content == "-") {
      return parseSequence(indent);
    }
    return parseMap(indent);
  }

  const std::string &error() const { return error_; }
  bool failed() const { return !error_.empty(); }

private:
  YamlNode parseValue(const std::string &raw, size_t indent) {
    const std::string value = trim(raw);

    // An empty value means the real value is the indented block below.
    if (value.empty()) {
      if (index_ < lines_.size() && lines_[index_].indent > indent) {
        return parseBlock(lines_[index_].indent);
      }
      return YamlNode{};
    }

    // Block scalars: the content is documentation we keep as one string.
    if (value == "|" || value == ">" || value == "|-" || value == ">-" ||
        value == "|+" || value == ">+") {
      YamlNode node;
      node.kind = YamlNode::Kind::Scalar;
      const bool folded = value[0] == '>';
      while (index_ < lines_.size() && lines_[index_].indent > indent) {
        if (!node.scalar.empty()) {
          node.scalar += folded ? ' ' : '\n';
        }
        node.scalar += lines_[index_].content;
        ++index_;
      }
      return node;
    }

    if (value.front() == '[' && value.back() == ']') {
      YamlNode node;
      node.kind = YamlNode::Kind::Sequence;
      for (const std::string &part :
           split_flow(value.substr(1, value.size() - 2))) {
        YamlNode item;
        item.kind = YamlNode::Kind::Scalar;
        item.scalar = unquote(part);
        node.sequence.push_back(std::move(item));
      }
      return node;
    }

    if (value.front() == '{' && value.back() == '}') {
      YamlNode node;
      node.kind = YamlNode::Kind::Map;
      for (const std::string &part :
           split_flow(value.substr(1, value.size() - 2))) {
        const size_t colon = find_key_separator(part);
        if (colon == std::string::npos) {
          continue;
        }
        YamlNode item;
        item.kind = YamlNode::Kind::Scalar;
        item.key = unquote(trim(part.substr(0, colon)));
        item.scalar = unquote(trim(part.substr(colon + 1)));
        node.entries.push_back(std::move(item));
      }
      return node;
    }

    YamlNode node;
    node.kind = YamlNode::Kind::Scalar;
    node.scalar = unquote(value);
    return node;
  }

  YamlNode parseMap(size_t indent) {
    YamlNode node;
    node.kind = YamlNode::Kind::Map;

    while (index_ < lines_.size() && !failed()) {
      const Line &line = lines_[index_];
      if (line.indent < indent) {
        break;
      }
      if (line.indent > indent) {
        fail(line, "unexpected indentation");
        break;
      }
      if (line.content.rfind("- ", 0) == 0) {
        break; // A sequence at this level ends the map.
      }

      const size_t colon = find_key_separator(line.content);
      if (colon == std::string::npos) {
        fail(line, "expected 'key: value'");
        break;
      }

      const std::string key = unquote(trim(line.content.substr(0, colon)));
      const std::string rest = line.content.substr(colon + 1);
      ++index_;
      node.entries.push_back(as_entry(key, parseValue(rest, indent)));
    }
    return node;
  }

  YamlNode parseSequence(size_t indent) {
    YamlNode node;
    node.kind = YamlNode::Kind::Sequence;

    while (index_ < lines_.size() && !failed()) {
      const Line &line = lines_[index_];
      if (line.indent < indent) {
        break;
      }
      if (line.indent > indent || (line.content.rfind("- ", 0) != 0 &&
                                   line.content != "-")) {
        break;
      }

      const std::string rest =
          line.content == "-" ? "" : trim(line.content.substr(2));
      // The item's own indent is where its content starts, so that a map
      // begun on this line continues on the lines below it.
      const size_t item_indent = indent + 2;
      ++index_;

      if (rest.empty()) {
        if (index_ < lines_.size() && lines_[index_].indent > indent) {
          node.sequence.push_back(parseBlock(lines_[index_].indent));
        } else {
          node.sequence.push_back(YamlNode{});
        }
        continue;
      }

      const size_t colon = find_key_separator(rest);
      const bool starts_a_map =
          colon != std::string::npos && rest.front() != '[' &&
          rest.front() != '{';

      if (!starts_a_map) {
        node.sequence.push_back(parseValue(rest, item_indent));
        continue;
      }

      // "- id: foo" opens a map whose remaining keys sit under `id`.
      YamlNode item;
      item.kind = YamlNode::Kind::Map;
      const std::string key = unquote(trim(rest.substr(0, colon)));
      item.entries.push_back(
          as_entry(key, parseValue(rest.substr(colon + 1), item_indent)));

      while (index_ < lines_.size() && !failed() &&
             lines_[index_].indent == item_indent &&
             lines_[index_].content.rfind("- ", 0) != 0) {
        const Line &next = lines_[index_];
        const size_t next_colon = find_key_separator(next.content);
        if (next_colon == std::string::npos) {
          fail(next, "expected 'key: value'");
          break;
        }
        const std::string next_key =
            unquote(trim(next.content.substr(0, next_colon)));
        const std::string next_rest = next.content.substr(next_colon + 1);
        ++index_;
        item.entries.push_back(
            as_entry(next_key, parseValue(next_rest, item_indent)));
      }

      node.sequence.push_back(std::move(item));
    }
    return node;
  }

  void fail(const Line &line, const std::string &what) {
    if (error_.empty()) {
      error_ = "line " + std::to_string(line.number) + ": " + what;
    }
  }

  std::vector<Line> lines_;
  size_t index_ = 0;
  std::string error_;
};

} // namespace

bool parse_yaml(const std::string &text, YamlNode &out, std::string &error) {
  std::vector<Line> lines;

  size_t begin = 0;
  size_t number = 0;
  while (begin <= text.size()) {
    ++number;
    size_t end = text.find('\n', begin);
    if (end == std::string::npos) {
      end = text.size();
    }

    std::string raw = text.substr(begin, end - begin);
    if (!raw.empty() && raw.back() == '\r') {
      raw.pop_back();
    }
    begin = end + 1;

    const std::string stripped = trim_right(strip_comment(raw));
    if (trim(stripped).empty()) {
      continue; // Blank and comment-only lines carry no structure.
    }
    if (stripped.find('\t') != std::string::npos) {
      error = "line " + std::to_string(number) +
              ": tabs are not valid indentation in YAML";
      return false;
    }
    if (trim(stripped) == "---") {
      continue; // A single document separator is harmless.
    }
    if (trim(stripped) == "...") {
      break;
    }

    Line line;
    line.number = number;
    line.indent = stripped.find_first_not_of(' ');
    line.content = stripped.substr(line.indent);
    lines.push_back(std::move(line));

    if (end == text.size()) {
      break;
    }
  }

  if (lines.empty()) {
    out = YamlNode{};
    error.clear();
    return true;
  }

  Parser parser(std::move(lines));
  YamlNode root = parser.parseBlock(0);
  if (parser.failed()) {
    error = parser.error();
    return false;
  }

  out = std::move(root);
  error.clear();
  return true;
}
