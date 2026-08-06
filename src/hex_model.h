#pragma once

#include "buffer.h"
#include "inspect.h"
#include "search.h"

#include <ftxui/component/screen_interactive.hpp>
#include <string>

// Normal keys act on the file; Search sends every keystroke to the query line.
enum class InputMode { Normal, Search };

struct HexModel {
  // Declared before `buffer`: Buffer's constructor starts the watcher thread,
  // whose callback dereferences `screen`, so `screen` must be bound first.
  ftxui::ScreenInteractive &screen;

  Buffer buffer;
  size_t viewport_size = 0;
  size_t viewport_offset = 0;
  size_t word_size = 4;
  size_t columns = 4;
  size_t move_count = 0;

  // TODO: change to a Command class
  std::string last_command = "";

  // View options.
  bool show_help = false;
  bool colour_bytes = true;
  Endianness endianness = Endianness::Little;

  // Search.
  InputMode mode = InputMode::Normal;
  std::string search_input;   // What is being typed on the query line.
  SearchPattern pattern;      // The last query that was run.
  std::string status_message; // Transient feedback: misses, parse errors.

  ftxui::Box content_box_;

  explicit HexModel(const std::string &filename,
                    ftxui::ScreenInteractive &screen);

  size_t bytesPerRow() const { return columns * (word_size > 0 ? word_size : 1); }

  void adjustViewport();
};
