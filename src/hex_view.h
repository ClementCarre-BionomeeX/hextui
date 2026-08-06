#pragma once

#include "hex_model.h"

#include <cstdint>
#include <ftxui/dom/elements.hpp>
#include <string>
#include <vector>

class HexView {
private:
  HexModel &model;

  // Bytes of the visible range that fall inside a search match. Rebuilt once
  // per frame by generate_content() rather than per byte.
  std::vector<bool> match_mask_;
  size_t match_base_ = 0;

  bool isMatch(size_t abs_pos) const;
  bool isSelected(size_t abs_pos) const;

  // Applies colour, selection, match and cursor styling, least specific first.
  ftxui::Element decorateByte(ftxui::Element element, uint8_t byte,
                              size_t abs_pos) const;

  ftxui::Element formatInspector(size_t index);
  ftxui::Element formatRuler();
  ftxui::Element entropyCell(size_t row_start, size_t length);
  ftxui::Element helpOverlay();
  ftxui::Element statusLine();
  std::vector<ftxui::Element> formatUtf8Row(size_t start, size_t length);
  std::vector<ftxui::Element> formatHexRow(size_t start, size_t length);

public:
  explicit HexView(HexModel &model) : model(model) {}

  std::vector<ftxui::Element> generate_content();
  std::string generate_infobar();
  ftxui::Element render();
};
