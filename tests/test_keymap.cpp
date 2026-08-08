#include "keymap.h"
#include "test_harness.h"

#include <set>
#include <string>

// The whole point of the table is that `?` and --help cannot disagree. These
// guard the properties both renderers rely on.
TEST(keymap_is_populated) {
  CHECK(!keymap().empty());
  size_t bindings = 0;
  for (const auto &section : keymap()) {
    CHECK(!section.title.empty());
    CHECK(!section.bindings.empty());
    bindings += section.bindings.size();
  }
  CHECK(bindings >= 10);
}

TEST(every_binding_is_described) {
  for (const auto &section : keymap()) {
    for (const auto &binding : section.bindings) {
      CHECK(!binding.keys.empty());
      CHECK(!binding.description.empty());
      // Both renderers pad to keymap_key_width(); a longer key would overflow.
      CHECK(binding.keys.size() <= keymap_key_width());
    }
  }
}

// Both renderers pad the key column with `width - keys.size()` spaces, which
// counts bytes. A multi-byte glyph there would silently misalign every row
// beside it, so the column stays ASCII.
TEST(key_names_are_ascii_so_the_padding_is_right) {
  for (const auto &section : keymap()) {
    for (const auto &binding : section.bindings) {
      for (const char c : binding.keys) {
        CHECK(static_cast<unsigned char>(c) < 0x80);
      }
    }
  }
}

TEST(no_key_is_documented_twice) {
  std::set<std::string> seen;
  for (const auto &section : keymap()) {
    for (const auto &binding : section.bindings) {
      CHECK(seen.insert(binding.keys).second);
    }
  }
}

TEST(help_text_mentions_every_binding) {
  const std::string text = keymap_to_text();
  CHECK(!text.empty());
  for (const auto &section : keymap()) {
    CHECK(text.find(section.title) != std::string::npos);
    for (const auto &binding : section.bindings) {
      CHECK(text.find(binding.keys) != std::string::npos);
      CHECK(text.find(binding.description) != std::string::npos);
    }
  }
}

// A binding that exists in the program but not here is invisible to the user;
// these are the ones the controller implements.
TEST(documents_the_keys_the_controller_handles) {
  const std::string text = keymap_to_text();
  for (const char *expected :
       {"/", "n N", "c", "E", "?", "q", "w b", "e", "Home End"}) {
    CHECK(text.find(expected) != std::string::npos);
  }
}
