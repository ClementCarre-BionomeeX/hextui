#pragma once

#include <string>
#include <vector>

// The single source of truth for hextui's keybindings.
//
// `--help`, the `?` overlay and (eventually) the man page all render this same
// table. Adding a binding in hex_controller.cpp means adding it here; there is
// nowhere else for the two to drift apart.

struct KeyBinding {
  std::string keys;
  std::string description;
};

struct KeySection {
  std::string title;
  std::vector<KeyBinding> bindings;
};

const std::vector<KeySection> &keymap();

// Plain-text rendering, indented two spaces, used by --help.
std::string keymap_to_text();

// Width of the widest key column, so renderers can align without guessing.
size_t keymap_key_width();
