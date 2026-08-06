#pragma once

#include "hex_model.h"

#include <ftxui/dom/elements.hpp>
#include <string>
#include <vector>

class HexView {
private:
  HexModel &model;

  ftxui::Element formatInspector(size_t index);
  std::vector<ftxui::Element> formatUtf8Row(size_t start, size_t length);
  std::vector<ftxui::Element> formatHexRow(size_t start, size_t length);

public:
  explicit HexView(HexModel &model) : model(model) {}

  std::vector<ftxui::Element> generate_content();
  std::string generate_infobar();
  ftxui::Element render();
};
