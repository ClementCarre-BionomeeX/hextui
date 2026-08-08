#include "ksy.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace {

// A schema is data, and data can be wrong or hostile. These bound what a bad
// one can cost: no unbounded recursion, no unbounded repeat, no unbounded
// field list.
constexpr size_t kMaxFields = 4000;
constexpr int kMaxDepth = 32;
constexpr size_t kMaxRepeat = 100000;

std::string lower(std::string text) {
  for (char &c : text) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return text;
}

// --------------------------------------------------------------------------
// Expressions
//
// Integer arithmetic and comparison over previously-parsed fields. Enough for
// `size: len_body` and `if: version > 1`, which is what the schemas in scope
// actually use.
// --------------------------------------------------------------------------

class ExprEval {
public:
  ExprEval(const std::string &text, const std::map<std::string, int64_t> &scope)
      : text_(text), scope_(scope) {}

  bool evaluate(int64_t &out) {
    pos_ = 0;
    ok_ = true;
    const int64_t value = parseComparison();
    skipSpace();
    if (!ok_ || pos_ != text_.size()) {
      return false;
    }
    out = value;
    return true;
  }

private:
  void skipSpace() {
    while (pos_ < text_.size() &&
           std::isspace(static_cast<unsigned char>(text_[pos_]))) {
      ++pos_;
    }
  }

  bool consume(const std::string &token) {
    skipSpace();
    if (text_.compare(pos_, token.size(), token) == 0) {
      pos_ += token.size();
      return true;
    }
    return false;
  }

  int64_t parseComparison() {
    int64_t left = parseAdditive();
    skipSpace();
    for (const char *op : {"==", "!=", "<=", ">="}) {
      if (consume(op)) {
        const int64_t right = parseAdditive();
        const std::string o = op;
        if (o == "==") return left == right;
        if (o == "!=") return left != right;
        if (o == "<=") return left <= right;
        return left >= right;
      }
    }
    if (consume("<")) {
      return left < parseAdditive();
    }
    if (consume(">")) {
      return left > parseAdditive();
    }
    return left;
  }

  int64_t parseAdditive() {
    int64_t value = parseMultiplicative();
    while (ok_) {
      skipSpace();
      if (consume("+")) {
        value += parseMultiplicative();
      } else if (pos_ < text_.size() && text_[pos_] == '-') {
        ++pos_;
        value -= parseMultiplicative();
      } else {
        break;
      }
    }
    return value;
  }

  int64_t parseMultiplicative() {
    int64_t value = parseUnary();
    while (ok_) {
      skipSpace();
      if (consume("*")) {
        value *= parseUnary();
      } else if (consume("/")) {
        const int64_t divisor = parseUnary();
        if (divisor == 0) {
          ok_ = false;
          return 0;
        }
        value /= divisor;
      } else if (consume("%")) {
        const int64_t divisor = parseUnary();
        if (divisor == 0) {
          ok_ = false;
          return 0;
        }
        value %= divisor;
      } else {
        break;
      }
    }
    return value;
  }

  int64_t parseUnary() {
    skipSpace();
    if (consume("-")) {
      return -parseUnary();
    }
    return parsePrimary();
  }

  int64_t parsePrimary() {
    skipSpace();
    if (pos_ >= text_.size()) {
      ok_ = false;
      return 0;
    }

    if (consume("(")) {
      const int64_t value = parseComparison();
      if (!consume(")")) {
        ok_ = false;
      }
      return value;
    }

    if (std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
      const size_t start = pos_;
      int base = 10;
      if (text_.compare(pos_, 2, "0x") == 0 || text_.compare(pos_, 2, "0X") == 0) {
        base = 16;
        pos_ += 2;
      }
      while (pos_ < text_.size() &&
             (std::isalnum(static_cast<unsigned char>(text_[pos_])) ||
              text_[pos_] == '_')) {
        ++pos_;
      }
      std::string digits = text_.substr(start, pos_ - start);
      digits.erase(std::remove(digits.begin(), digits.end(), '_'), digits.end());
      try {
        return static_cast<int64_t>(std::stoll(digits, nullptr, base));
      } catch (const std::exception &) {
        ok_ = false;
        return 0;
      }
    }

    if (std::isalpha(static_cast<unsigned char>(text_[pos_])) ||
        text_[pos_] == '_') {
      const size_t start = pos_;
      while (pos_ < text_.size() &&
             (std::isalnum(static_cast<unsigned char>(text_[pos_])) ||
              text_[pos_] == '_')) {
        ++pos_;
      }
      const std::string name = text_.substr(start, pos_ - start);
      if (name == "true") return 1;
      if (name == "false") return 0;

      const auto it = scope_.find(name);
      if (it == scope_.end()) {
        ok_ = false; // Unknown name: refuse rather than assume zero.
        return 0;
      }
      return it->second;
    }

    ok_ = false;
    return 0;
  }

  const std::string &text_;
  const std::map<std::string, int64_t> &scope_;
  size_t pos_ = 0;
  bool ok_ = true;
};

// --------------------------------------------------------------------------
// Built-in types
// --------------------------------------------------------------------------

struct Builtin {
  size_t width = 0;
  bool is_signed = false;
  bool is_float = false;
  bool has_endian = false; // The name carried its own le/be suffix.
  bool big_endian = false;
};

bool builtin_type(const std::string &name, Builtin &out) {
  std::string base = name;
  Builtin info;

  if (base.size() > 2) {
    const std::string suffix = base.substr(base.size() - 2);
    if (suffix == "le" || suffix == "be") {
      info.has_endian = true;
      info.big_endian = (suffix == "be");
      base = base.substr(0, base.size() - 2);
    }
  }

  if (base.size() != 2) {
    return false;
  }
  const char kind = base[0];
  const char digit = base[1];
  if (digit < '1' || digit > '8') {
    return false;
  }
  const size_t width = static_cast<size_t>(digit - '0');

  if (kind == 'u' || kind == 's') {
    if (width != 1 && width != 2 && width != 4 && width != 8) {
      return false;
    }
    info.width = width;
    info.is_signed = (kind == 's');
  } else if (kind == 'f') {
    if (width != 4 && width != 8) {
      return false;
    }
    info.width = width;
    info.is_float = true;
  } else {
    return false;
  }

  out = info;
  return true;
}

// --------------------------------------------------------------------------
// Interpreter
// --------------------------------------------------------------------------

class Interpreter {
public:
  Interpreter(const KsySpec &spec, const BlockReader &read, size_t file_size,
              Structure &out)
      : spec_(spec), read_(read), file_size_(file_size), out_(out) {}

  void run() {
    const YamlNode *seq = spec_.root.find("seq");
    if (seq == nullptr || !seq->isSequence()) {
      note("schema has no top-level seq");
      return;
    }
    std::map<std::string, int64_t> scope;
    size_t pos = 0;
    parseSeq(*seq, pos, 0, scope);
  }

private:
  bool has(size_t offset, size_t n) const {
    return offset <= file_size_ && file_size_ - offset >= n;
  }

  bool bytes(size_t offset, uint8_t *dst, size_t n) const {
    if (n == 0) {
      return true;
    }
    if (!has(offset, n)) {
      return false;
    }
    return read_(offset, dst, n) == n;
  }

  void note(const std::string &what) {
    if (out_.note.empty()) {
      out_.note = what;
    }
  }

  void emit(size_t offset, size_t length, int depth, const std::string &name,
            const std::string &value) {
    if (out_.fields.size() >= kMaxFields || offset >= file_size_) {
      return;
    }
    Field field;
    field.offset = offset;
    field.length = std::min(length, file_size_ - offset);
    field.depth = depth;
    field.name = name;
    field.value = value;
    out_.fields.push_back(std::move(field));
  }

  bool evaluate(const std::string &expr,
                const std::map<std::string, int64_t> &scope, int64_t &out) {
    ExprEval eval(expr, scope);
    if (!eval.evaluate(out)) {
      note("cannot evaluate expression: " + expr);
      return false;
    }
    return true;
  }

  uint64_t load_int(const uint8_t *raw, size_t width, bool big_endian) const {
    uint64_t value = 0;
    for (size_t i = 0; i < width; ++i) {
      const uint8_t byte = big_endian ? raw[i] : raw[width - 1 - i];
      value = (value << 8) | byte;
    }
    return value;
  }

  // The literal bytes a `contents:` node describes: integers are bytes,
  // strings contribute their own.
  std::vector<uint8_t> contentsOf(const YamlNode &node) const {
    std::vector<uint8_t> expected;
    const auto append = [&expected](const std::string &text) {
      const std::string trimmed = text;
      // A bare number is one byte; anything else is its characters.
      try {
        size_t consumed = 0;
        const int base = (trimmed.rfind("0x", 0) == 0 ||
                          trimmed.rfind("0X", 0) == 0)
                             ? 16
                             : 10;
        const long value = std::stol(trimmed, &consumed, base);
        if (consumed == trimmed.size() && value >= 0 && value <= 255) {
          expected.push_back(static_cast<uint8_t>(value));
          return;
        }
      } catch (const std::exception &) {
        // Not a number: fall through and take the characters.
      }
      for (const char c : trimmed) {
        expected.push_back(static_cast<uint8_t>(c));
      }
    };

    if (node.isScalar()) {
      append(node.scalar);
    } else if (node.isSequence()) {
      for (const YamlNode &item : node.sequence) {
        if (item.isScalar()) {
          append(item.scalar);
        }
      }
    }
    return expected;
  }

  const YamlNode *userType(const std::string &name) const {
    const YamlNode *types = spec_.root.find("types");
    if (types == nullptr) {
      return nullptr;
    }
    return types->find(name);
  }

  void parseSeq(const YamlNode &seq, size_t &pos, int depth,
                std::map<std::string, int64_t> &scope) {
    if (depth > kMaxDepth) {
      note("type nesting is too deep");
      return;
    }

    for (const YamlNode &attr : seq.sequence) {
      if (out_.fields.size() >= kMaxFields || !out_.note.empty()) {
        return;
      }
      if (!attr.isMap()) {
        continue;
      }
      parseAttr(attr, pos, depth, scope);
    }
  }

  void parseAttr(const YamlNode &attr, size_t &pos, int depth,
                 std::map<std::string, int64_t> &scope) {
    // Refuse the parts of the language this does not implement, rather than
    // producing a field tree that looks complete and is not.
    for (const char *unsupported : {"process", "instances", "io"}) {
      if (attr.find(unsupported) != nullptr) {
        note(std::string("schema uses '") + unsupported +
             "', which hextui does not implement");
        return;
      }
    }
    const YamlNode *type_node = attr.find("type");
    if (type_node != nullptr && type_node->isMap()) {
      note("schema uses a switch-on type, which hextui does not implement");
      return;
    }

    const std::string name = attr.text("id", "(anonymous)");

    const YamlNode *if_node = attr.find("if");
    if (if_node != nullptr && if_node->isScalar()) {
      int64_t condition = 0;
      if (!evaluate(if_node->scalar, scope, condition)) {
        return;
      }
      if (condition == 0) {
        return;
      }
    }

    size_t repeat = 1;
    bool repeating = false;
    const std::string repeat_kind = attr.text("repeat");
    if (!repeat_kind.empty()) {
      repeating = true;
      if (repeat_kind == "expr") {
        int64_t count = 0;
        const std::string expr = attr.text("repeat-expr");
        if (expr.empty() || !evaluate(expr, scope, count) || count < 0) {
          note("bad repeat-expr on '" + name + "'");
          return;
        }
        repeat = static_cast<size_t>(count);
      } else if (repeat_kind == "eos") {
        repeat = kMaxRepeat; // Bounded below by running out of file.
      } else {
        note("repeat: " + repeat_kind + " is not implemented");
        return;
      }
    }

    for (size_t i = 0; i < repeat && repeat <= kMaxRepeat; ++i) {
      if (pos >= file_size_ || out_.fields.size() >= kMaxFields) {
        if (repeat_kind == "eos") {
          return; // Reaching the end is how `repeat: eos` finishes.
        }
        if (pos >= file_size_) {
          note("'" + name + "' runs past the end of the file");
        }
        return;
      }

      const std::string label =
          repeating ? name + "[" + std::to_string(i) + "]" : name;
      if (!parseOne(attr, label, pos, depth, scope, !repeating)) {
        return;
      }
    }
  }

  // Returns false when the walk cannot continue.
  bool parseOne(const YamlNode &attr, const std::string &label, size_t &pos,
                int depth, std::map<std::string, int64_t> &scope,
                bool bind_scope) {
    const std::string type = attr.text("type");

    // contents: fixed bytes, and a chance to say when they are wrong.
    const YamlNode *contents = attr.find("contents");
    if (contents != nullptr) {
      const std::vector<uint8_t> expected = contentsOf(*contents);
      std::vector<uint8_t> actual(expected.size());
      if (!bytes(pos, actual.data(), expected.size())) {
        note("'" + label + "' runs past the end of the file");
        return false;
      }
      const bool matched = (actual == expected);
      emit(pos, expected.size(), depth, label,
           matched ? "magic, matches" : "magic, DOES NOT match");
      pos += expected.size();
      return true;
    }

    // An explicit size, in bytes.
    size_t size = 0;
    bool have_size = false;
    const YamlNode *size_node = attr.find("size");
    if (size_node != nullptr && size_node->isScalar()) {
      int64_t value = 0;
      if (!evaluate(size_node->scalar, scope, value) || value < 0) {
        return false;
      }
      size = static_cast<size_t>(value);
      have_size = true;
    } else if (attr.find("size-eos") != nullptr) {
      size = file_size_ - pos;
      have_size = true;
    }

    Builtin builtin;
    if (!type.empty() && builtin_type(type, builtin)) {
      uint8_t raw[8];
      if (!bytes(pos, raw, builtin.width)) {
        note("'" + label + "' runs past the end of the file");
        return false;
      }
      const bool big =
          builtin.has_endian ? builtin.big_endian : spec_.big_endian;

      std::string shown;
      int64_t bound = 0;
      if (builtin.is_float) {
        if (builtin.width == 4) {
          const uint32_t bits = static_cast<uint32_t>(load_int(raw, 4, big));
          float f = 0;
          std::memcpy(&f, &bits, sizeof(f));
          shown = std::to_string(f);
        } else {
          const uint64_t bits = load_int(raw, 8, big);
          double d = 0;
          std::memcpy(&d, &bits, sizeof(d));
          shown = std::to_string(d);
        }
      } else {
        const uint64_t value = load_int(raw, builtin.width, big);
        if (builtin.is_signed) {
          const size_t bits = builtin.width * 8;
          int64_t signed_value = static_cast<int64_t>(value);
          if (bits < 64 && (value & (1ull << (bits - 1))) != 0) {
            signed_value = static_cast<int64_t>(value) -
                           static_cast<int64_t>(1ull << bits);
          }
          shown = std::to_string(signed_value);
          bound = signed_value;
        } else {
          shown = std::to_string(value);
          bound = static_cast<int64_t>(value);
        }
        if (bind_scope) {
          scope[attr.text("id")] = bound;
        }
      }

      emit(pos, builtin.width, depth, label, shown);
      pos += builtin.width;
      return true;
    }

    if (type == "str" || type == "strz") {
      size_t length = size;
      if (type == "strz") {
        // Null-terminated: find the terminator rather than trusting a size.
        length = 0;
        uint8_t byte = 0;
        while (pos + length < file_size_ && length < 4096 &&
               bytes(pos + length, &byte, 1) && byte != 0) {
          ++length;
        }
        ++length; // The terminator belongs to the field.
      } else if (!have_size) {
        note("'" + label + "' is a str with no size");
        return false;
      }

      std::vector<uint8_t> raw(length);
      if (!bytes(pos, raw.data(), length)) {
        note("'" + label + "' runs past the end of the file");
        return false;
      }
      std::string shown;
      for (const uint8_t c : raw) {
        if (c == 0) {
          break;
        }
        shown += (c >= 32 && c <= 126) ? static_cast<char>(c) : '.';
      }
      emit(pos, length, depth, label, "\"" + shown + "\"");
      pos += length;
      return true;
    }

    // A user-defined type: recurse into its own seq.
    if (!type.empty()) {
      const YamlNode *user = userType(type);
      if (user == nullptr) {
        note("unknown type '" + type + "' on '" + label + "'");
        return false;
      }
      const YamlNode *inner = user->find("seq");
      if (inner == nullptr || !inner->isSequence()) {
        note("type '" + type + "' has no seq");
        return false;
      }

      const size_t start = pos;
      // The parent's field spans whatever its children consume, so it is
      // emitted first and its length patched once they are known.
      const size_t index = out_.fields.size();
      emit(start, 1, depth, label, type);

      std::map<std::string, int64_t> inner_scope;
      parseSeq(*inner, pos, depth + 1, inner_scope);

      if (index < out_.fields.size() && out_.fields[index].offset == start) {
        out_.fields[index].length =
            std::min(pos - start, file_size_ - start);
      }
      return out_.note.empty();
    }

    // No type at all: a raw run of bytes, which needs a size.
    if (!have_size) {
      note("'" + label + "' has neither a type nor a size");
      return false;
    }
    if (!has(pos, size)) {
      note("'" + label + "' runs past the end of the file");
      return false;
    }
    emit(pos, size, depth, label, std::to_string(size) + " bytes");
    pos += size;
    return true;
  }

  const KsySpec &spec_;
  const BlockReader &read_;
  size_t file_size_;
  Structure &out_;
};

} // namespace

bool load_ksy(const std::string &text, KsySpec &out, std::string &error) {
  YamlNode root;
  if (!parse_yaml(text, root, error)) {
    return false;
  }
  if (!root.isMap()) {
    error = "a .ksy file must be a mapping at the top level";
    return false;
  }

  const YamlNode *meta = root.find("meta");
  if (meta == nullptr || !meta->isMap()) {
    error = "missing 'meta' section";
    return false;
  }

  KsySpec spec;
  spec.id = meta->text("id");
  if (spec.id.empty()) {
    error = "meta has no 'id'";
    return false;
  }
  spec.title = meta->text("title", spec.id);

  const std::string endian = lower(meta->text("endian", "le"));
  if (endian == "be") {
    spec.big_endian = true;
  } else if (endian != "le") {
    // A switch-on endian is part of the language this does not implement.
    error = "meta endian must be 'le' or 'be'";
    return false;
  }

  const YamlNode *extensions = meta->find("file-extension");
  if (extensions != nullptr) {
    if (extensions->isScalar()) {
      spec.extensions.push_back(lower(extensions->scalar));
    } else if (extensions->isSequence()) {
      for (const YamlNode &item : extensions->sequence) {
        if (item.isScalar()) {
          spec.extensions.push_back(lower(item.scalar));
        }
      }
    }
  }

  if (root.find("seq") == nullptr) {
    error = "schema has no top-level 'seq'";
    return false;
  }

  spec.root = std::move(root);
  out = std::move(spec);
  error.clear();
  return true;
}

bool load_ksy_file(const std::string &path, KsySpec &out, std::string &error) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    error = "cannot read " + path;
    return false;
  }
  std::ostringstream buffer;
  buffer << file.rdbuf();

  if (!load_ksy(buffer.str(), out, error)) {
    error = path + ": " + error;
    return false;
  }
  out.path = path;
  return true;
}

Structure apply_ksy(const KsySpec &spec, const BlockReader &read,
                    size_t file_size) {
  Structure structure;
  if (!spec.valid() || file_size == 0) {
    return structure;
  }

  structure.format = spec.title.empty() ? spec.id : spec.title;
  Interpreter interpreter(spec, read, file_size, structure);
  interpreter.run();

  // A schema that produced nothing is not a description of this file.
  if (structure.fields.empty()) {
    structure.format.clear();
  }
  return structure;
}

namespace {
// Set once from the config file, before anything reads the paths. The
// environment is looked up first regardless, so `HEXTUI_FORMATS=… hextui f`
// still overrides the file for one run.
std::string configured_formats_directory;
} // namespace

void set_formats_directory(const std::string &directory) {
  configured_formats_directory = directory;
}

std::vector<std::string> ksy_search_paths() {
  std::vector<std::string> paths;

  if (const char *override_path = std::getenv("HEXTUI_FORMATS")) {
    if (*override_path != '\0') {
      paths.emplace_back(override_path);
    }
  }

  if (!configured_formats_directory.empty()) {
    paths.push_back(configured_formats_directory);
  }

  if (const char *xdg = std::getenv("XDG_CONFIG_HOME")) {
    if (*xdg != '\0') {
      paths.push_back(std::string(xdg) + "/hextui/formats");
    }
  } else if (const char *home = std::getenv("HOME")) {
    if (*home != '\0') {
      paths.push_back(std::string(home) + "/.config/hextui/formats");
    }
  }

  // Alongside the installed binary, so the schemas that ship with hextui work
  // without any configuration.
#ifdef HEXTUI_FORMATS_DIR
  paths.emplace_back(HEXTUI_FORMATS_DIR);
#endif

  // And the working tree, so a schema can be tried without installing it.
  paths.emplace_back("formats");
  return paths;
}

std::vector<KsySpec> load_ksy_directory(const std::string &directory) {
  std::vector<KsySpec> specs;

  std::error_code code;
  if (!std::filesystem::is_directory(directory, code)) {
    return specs;
  }

  for (const auto &entry :
       std::filesystem::directory_iterator(directory, code)) {
    if (code) {
      break;
    }
    if (!entry.is_regular_file(code) || entry.path().extension() != ".ksy") {
      continue;
    }
    KsySpec spec;
    std::string error;
    if (load_ksy_file(entry.path().string(), spec, error)) {
      specs.push_back(std::move(spec));
    }
  }
  return specs;
}

std::vector<KsySpec> load_ksy_path() {
  std::vector<KsySpec> specs;
  for (const std::string &directory : ksy_search_paths()) {
    for (KsySpec &spec : load_ksy_directory(directory)) {
      specs.push_back(std::move(spec));
    }
  }
  return specs;
}

const KsySpec *choose_ksy(const std::vector<KsySpec> &specs,
                          const std::string &filename) {
  const size_t dot = filename.find_last_of('.');
  if (dot == std::string::npos) {
    return nullptr;
  }
  const std::string extension = lower(filename.substr(dot + 1));
  if (extension.empty()) {
    return nullptr;
  }

  for (const KsySpec &spec : specs) {
    for (const std::string &candidate : spec.extensions) {
      if (candidate == extension) {
        return &spec;
      }
    }
  }
  return nullptr;
}
