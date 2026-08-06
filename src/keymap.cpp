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
           {"g G, Home End", "start / end of file"},
           {"<n>G", "go to offset n"},
           {"Ctrl-D Ctrl-U", "half a screen down / up"},
           {"Ctrl-F Ctrl-B", "a screen down / up"},
           {"zz zt zb", "put the cursor row centre / top / bottom"},
           {"<n><key>", "repeat: 12l moves 12 bytes right"},
       }},
      {"Search",
       {
           {"/", "search for bytes or text"},
           {"n N", "next / previous match"},
       }},
      {"Selection",
       {
           {"v", "start / clear a selection"},
           {"y", "copy the selection to the clipboard"},
           {"Y", "cycle the copy format"},
       }},
      {"Commands",
       {
           {":<n>, :0x1f4", "go to an offset"},
           {":$", "go to the last byte"},
           {":set columns=8", "set columns, or words=<n>"},
           {":w <file>", "write the selection out"},
           {":copy <fmt>", "copy as hex, c, python or base64"},
           {":q", "quit"},
       }},
      {"View",
       {
           {"+ -", "add / remove a column"},
           {"Alt+ Alt-", "grow / shrink the word size"},
           {"c", "colour bytes by class"},
           {"%", "show the entropy ribbon"},
           {"r", "reload the file"},
       }},
      {"Inspector",
       {
           {"E", "toggle little / big endian"},
           {"B", "cycle the number base"},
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
