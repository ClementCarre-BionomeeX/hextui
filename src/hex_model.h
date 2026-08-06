#pragma once

#include "buffer.h"

#include <ftxui/component/screen_interactive.hpp>
#include <string>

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

  ftxui::Box content_box_;

  explicit HexModel(const std::string &filename,
                    ftxui::ScreenInteractive &screen);

  void adjustViewport();
};
