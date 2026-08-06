#pragma once

#include "buffer.h"
#include "export.h"
#include "inspect.h"
#include "search.h"

#include <ftxui/component/screen_interactive.hpp>
#include <string>

// Normal keys act on the file; the other two send every keystroke to the
// query or command line at the foot of the screen.
enum class InputMode { Normal, Search, Command };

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
  bool show_entropy = false;
  Endianness endianness = Endianness::Little;
  NumberBase number_base = NumberBase::Decimal;

  // Set once at startup from the leading bytes; empty when unrecognised.
  std::string format_name;

  // Selection. `anchor` is where `v` was pressed; the cursor is the other end.
  bool selecting = false;
  size_t selection_anchor = 0;

  ExportFormat export_format = ExportFormat::Hex;

  // Search and the command line.
  InputMode mode = InputMode::Normal;
  std::string search_input;   // What is being typed after `/`.
  std::string command_input;  // What is being typed after `:`.
  SearchPattern pattern;      // The last query that was run.
  std::string status_message; // Transient feedback: misses, errors, exports.

  // `z` is a prefix: zz, zt and zb all start with it.
  bool pending_z = false;

  ftxui::Box content_box_;

  explicit HexModel(const std::string &filename,
                    ftxui::ScreenInteractive &screen);

  size_t bytesPerRow() const { return columns * (word_size > 0 ? word_size : 1); }

  // Rows of data the screen can show, derived from the reflected box rather
  // than from `viewport_size`. The controller must not depend on a render
  // having already happened: on the very first keystroke it has not, and a
  // page scroll would otherwise move by nothing.
  size_t rowsPerScreen() const;

  // Inclusive byte range currently selected. Returns false when nothing is.
  bool selectionRange(size_t &begin, size_t &end) const;

  void adjustViewport();

  // Places `row` at the top, middle or bottom of the viewport.
  void scrollTo(size_t row_offset);
};
