#pragma once

#include "hex_model.h"

#include <ftxui/component/event.hpp>

class HexController {
private:
  HexModel &model;

  // Consumes a keystroke destined for the `/` query line.
  bool processSearchInput(ftxui::Event const &event);

  // Runs the active pattern `repeat` times from the cursor, reporting misses
  // through the model's status message.
  void runSearch(bool forward, size_t repeat);

public:
  explicit HexController(HexModel &model);

  bool processEvent(ftxui::Event const &event);
};
