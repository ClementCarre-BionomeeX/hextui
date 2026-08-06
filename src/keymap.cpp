#include "keymap.h"

#include <algorithm>
#include <sstream>

const std::vector<KeySection> &keymap() {
  static const std::vector<KeySection> sections = {
      {"Movement",
       {
           {"h l, Left Right", "move one byte"},
           {"j k, Down Up", "move one row"},
           {"w b", "next / previous word start"},
           {"e", "end of word"},
           {"Home End", "start / end of file"},
           {"<n><key>", "repeat: 12l moves 12 bytes right"},
       }},
      {"Search",
       {
           {"/", "search for bytes or text"},
           {"n N", "next / previous match"},
       }},
      {"View",
       {
           {"+ -", "add / remove a column"},
           {"Alt+ Alt-", "grow / shrink the word size"},
           {"c", "colour bytes by class"},
           {"r", "reload the file"},
       }},
      {"Inspector",
       {
           {"E", "toggle little / big endian"},
       }},
      {"Other",
       {
           {"?", "show this help"},
           {"q", "quit"},
       }},
  };
  return sections;
}

size_t keymap_key_width() {
  size_t width = 0;
  for (const auto &section : keymap()) {
    for (const auto &binding : section.bindings) {
      width = std::max(width, binding.keys.size());
    }
  }
  return width;
}

std::string keymap_to_text() {
  const size_t width = keymap_key_width();

  std::ostringstream out;
  bool first = true;
  for (const auto &section : keymap()) {
    if (!first) {
      out << "\n";
    }
    first = false;

    out << section.title << ":\n";
    for (const auto &binding : section.bindings) {
      out << "  " << binding.keys
          << std::string(width - binding.keys.size() + 2, ' ')
          << binding.description << "\n";
    }
  }
  return out.str();
}
