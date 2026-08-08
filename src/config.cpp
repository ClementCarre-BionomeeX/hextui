#include "config.h"

#include "yaml.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace {

std::string lower(const std::string &text) {
  std::string out = text;
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return out;
}

// Reads a key that must be a small positive number.
void read_size(const YamlNode &root, const char *key, size_t &target,
               size_t low, size_t high, std::vector<std::string> &warnings) {
  const YamlNode *node = root.find(key);
  if (node == nullptr) {
    return;
  }
  const std::string text = node->scalar;
  size_t value = 0;
  bool digits = !text.empty();
  for (const char c : text) {
    if (!std::isdigit(static_cast<unsigned char>(c))) {
      digits = false;
      break;
    }
    value = value * 10 + static_cast<size_t>(c - '0');
    if (value > high) {
      break;
    }
  }
  if (!digits || value < low || value > high) {
    warnings.push_back(std::string(key) + ": expected a number from " +
                       std::to_string(low) + " to " + std::to_string(high) +
                       ", got \"" + text + "\"");
    return;
  }
  target = value;
}

void read_bool(const YamlNode &root, const char *key, bool &target,
               std::vector<std::string> &warnings) {
  const YamlNode *node = root.find(key);
  if (node == nullptr) {
    return;
  }
  const std::string text = lower(node->scalar);
  if (text == "true" || text == "yes" || text == "on" || text == "1") {
    target = true;
  } else if (text == "false" || text == "no" || text == "off" || text == "0") {
    target = false;
  } else {
    warnings.push_back(std::string(key) + ": expected true or false, got \"" +
                       node->scalar + "\"");
  }
}

std::string from_env(const char *name);

// A path in a config file is written the way it would be typed, and that
// includes `~`. Nothing else does shell expansion here: `$HOME` stays
// literal, because a config file is not a shell.
std::string expand_tilde(const std::string &path) {
  if (path.empty() || path[0] != '~') {
    return path;
  }
  if (path.size() > 1 && path[1] != '/') {
    return path; // ~otheruser is not supported, and guessing would be worse.
  }
  const std::string home = from_env("HOME");
  if (home.empty()) {
    return path;
  }
  return home + path.substr(1);
}

void read_path(const YamlNode &root, const char *key, std::string &target) {
  const YamlNode *node = root.find(key);
  if (node != nullptr && !node->scalar.empty()) {
    target = expand_tilde(node->scalar);
  }
}

void read_colour(const YamlNode &theme, const char *key, std::string &target,
                 std::vector<std::string> &warnings) {
  const YamlNode *node = theme.find(key);
  if (node == nullptr || node->scalar.empty()) {
    return;
  }
  ftxui::Color parsed;
  if (!parse_colour(node->scalar, parsed)) {
    warnings.push_back(std::string("theme.") + key + ": \"" + node->scalar +
                       "\" is not a colour name or #rrggbb");
    return;
  }
  target = node->scalar;
}

// Every key the file may contain, so a typo is reported rather than ignored.
const std::vector<std::string> &known_keys() {
  static const std::vector<std::string> keys = {
      "columns", "words",   "colour", "color",   "entropy", "minimap",
      "mmap",    "endian",  "base",   "export",  "formats", "notes",
      "theme",
  };
  return keys;
}

const std::vector<std::string> &known_theme_keys() {
  static const std::vector<std::string> keys = {
      "zero",         "whitespace",  "printable",   "control",
      "high",         "note",        "diff",        "selection",
      "match",        "entropy_high", "entropy_mid", "entropy_low",
      "entropy_flat",
  };
  return keys;
}

bool contains(const std::vector<std::string> &values,
              const std::string &want) {
  return std::find(values.begin(), values.end(), want) != values.end();
}

std::string from_env(const char *name) {
  if (const char *value = std::getenv(name)) {
    if (*value != '\0') {
      return value;
    }
  }
  return "";
}

} // namespace

std::string config_path() {
  const std::string override_path = from_env("HEXTUI_CONFIG");
  if (!override_path.empty()) {
    return override_path;
  }
  const std::string xdg = from_env("XDG_CONFIG_HOME");
  if (!xdg.empty()) {
    return xdg + "/hextui/config.yaml";
  }
  const std::string home = from_env("HOME");
  if (!home.empty()) {
    return home + "/.config/hextui/config.yaml";
  }
  return "";
}

Config parse_config(const std::string &text) {
  Config config;

  YamlNode root;
  std::string error;
  if (!parse_yaml(text, root, error)) {
    config.warnings.push_back("cannot read the config file: " + error);
    return config;
  }
  if (!root.isMap()) {
    // An empty document is a perfectly good config: it means "all defaults".
    return config;
  }

  read_size(root, "columns", config.columns, 1, 64, config.warnings);
  read_size(root, "words", config.words, 1, 16, config.warnings);

  // Both spellings, because arguing about it in a config file is worse than
  // accepting both.
  read_bool(root, "colour", config.colour, config.warnings);
  read_bool(root, "color", config.colour, config.warnings);
  read_bool(root, "entropy", config.entropy, config.warnings);
  read_bool(root, "minimap", config.minimap, config.warnings);
  read_bool(root, "mmap", config.mmap, config.warnings);

  if (const YamlNode *node = root.find("endian")) {
    const std::string value = lower(node->scalar);
    if (value == "little" || value == "le") {
      config.endianness = Endianness::Little;
    } else if (value == "big" || value == "be") {
      config.endianness = Endianness::Big;
    } else {
      config.warnings.push_back("endian: expected little or big, got \"" +
                                node->scalar + "\"");
    }
  }

  if (const YamlNode *node = root.find("base")) {
    const std::string value = lower(node->scalar);
    if (value == "decimal" || value == "dec") {
      config.base = NumberBase::Decimal;
    } else if (value == "hex" || value == "hexadecimal") {
      config.base = NumberBase::Hex;
    } else if (value == "binary" || value == "bin") {
      config.base = NumberBase::Binary;
    } else if (value == "octal" || value == "oct") {
      config.base = NumberBase::Octal;
    } else {
      config.warnings.push_back(
          "base: expected decimal, hex, binary or octal, got \"" +
          node->scalar + "\"");
    }
  }

  if (const YamlNode *node = root.find("export")) {
    ExportFormat format = ExportFormat::Hex;
    if (parse_export_format(lower(node->scalar), format)) {
      config.export_format = format;
    } else {
      config.warnings.push_back(
          "export: expected hex, c, python or base64, got \"" + node->scalar +
          "\"");
    }
  }

  read_path(root, "formats", config.formats_dir);
  read_path(root, "notes", config.notes_dir);

  if (const YamlNode *theme = root.find("theme")) {
    read_colour(*theme, "zero", config.theme.zero, config.warnings);
    read_colour(*theme, "whitespace", config.theme.whitespace,
                config.warnings);
    read_colour(*theme, "printable", config.theme.printable, config.warnings);
    read_colour(*theme, "control", config.theme.control, config.warnings);
    read_colour(*theme, "high", config.theme.high, config.warnings);
    read_colour(*theme, "note", config.theme.note, config.warnings);
    read_colour(*theme, "diff", config.theme.diff, config.warnings);
    read_colour(*theme, "selection", config.theme.selection, config.warnings);
    read_colour(*theme, "match", config.theme.match, config.warnings);
    read_colour(*theme, "entropy_high", config.theme.entropy_high,
                config.warnings);
    read_colour(*theme, "entropy_mid", config.theme.entropy_mid,
                config.warnings);
    read_colour(*theme, "entropy_low", config.theme.entropy_low,
                config.warnings);
    read_colour(*theme, "entropy_flat", config.theme.entropy_flat,
                config.warnings);

    for (const YamlNode &entry : theme->entries) {
      if (!contains(known_theme_keys(), entry.key)) {
        config.warnings.push_back("theme." + entry.key + ": unknown setting");
      }
    }
  }

  // A misspelt key would otherwise do nothing at all, silently, which is the
  // single most annoying way for a config file to behave.
  for (const YamlNode &entry : root.entries) {
    if (!contains(known_keys(), entry.key)) {
      config.warnings.push_back(entry.key + ": unknown setting");
    }
  }

  return config;
}

bool load_config_file(const std::string &path, Config &out) {
  if (path.empty()) {
    return false;
  }
  std::ifstream file(path);
  if (!file) {
    return false; // Absent is the normal case.
  }
  std::ostringstream buffer;
  buffer << file.rdbuf();
  out = parse_config(buffer.str());
  return true;
}
