#pragma once

#include "hex_model.h"

#include <ftxui/component/event.hpp>

#include <cstdint>
#include <vector>

class HexController {
private:
  HexModel &model;

  // Consumes a keystroke destined for the `/` query or `:` command line.
  bool processSearchInput(ftxui::Event const &event);
  bool processCommandInput(ftxui::Event const &event);

  // Runs the active pattern `repeat` times from the cursor, reporting misses
  // through the model's status message.
  void runSearch(bool forward, size_t repeat);

  // Acts on a parsed `:` command.
  void runExCommand(const std::string &line);

  // The selection, or the byte under the cursor when nothing is selected.
  std::vector<uint8_t> currentBytes() const;

  void yankSelection();
  void writeSelection(const std::string &path);

  // z-prefixed placement: 't' top, 'z' centre, 'b' bottom.
  void placeCursorRow(char where);

  void scrollRows(bool down, size_t rows);

public:
  explicit HexController(HexModel &model);

  bool processEvent(ftxui::Event const &event);
};
