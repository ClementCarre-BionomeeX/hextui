#pragma once

#include "hex_model.h"

#include <cstdint>
#include <ftxui/dom/elements.hpp>
#include <string>
#include <vector>

class HexView {
private:
  HexModel &model;

  // Bytes of the visible range that fall inside a search match, and those that
  // differ from the file being compared against. Both are rebuilt once per
  // frame by generate_content() rather than tested per byte: the diff mask in
  // particular costs two reads a frame this way instead of two per byte.
  std::vector<bool> match_mask_;
  std::vector<bool> diff_mask_;
  size_t match_base_ = 0;

  bool isMatch(size_t abs_pos) const;
  bool isSelected(size_t abs_pos) const;
  bool isDifferent(size_t abs_pos) const;

  // True when `abs_pos` lies in the same structure field as the cursor.
  bool isInCursorField(size_t abs_pos) const;
  // Recomputed once per frame by generate_content().
  size_t field_begin_ = 0;
  size_t field_end_ = 0;

  // Applies colour, selection, match and cursor styling, least specific first.
  ftxui::Element decorateByte(ftxui::Element element, uint8_t byte,
                              size_t abs_pos) const;

  ftxui::Element formatInspector(size_t index);
  ftxui::Element diffRow(size_t index);
  ftxui::Element formatStructure(size_t index);
  ftxui::Element picturePane();

  // Reflected from the last frame, so the picture can be built at whatever
  // size the pane turned out to be.
  ftxui::Box picture_box_;
  ftxui::Element formatRuler();
  ftxui::Element entropyCell(size_t row_start, size_t length);
  ftxui::Element minimapCell(size_t row_index);
  ftxui::Element helpOverlay();
  ftxui::Element marksOverlay();
  ftxui::Element hashOverlay();
  ftxui::Element verifyOverlay();
  ftxui::Element statusLine();
  std::vector<ftxui::Element> formatUtf8Row(size_t start, size_t length);
  std::vector<ftxui::Element> formatHexRow(size_t start, size_t length);

public:
  explicit HexView(HexModel &model) : model(model) {}

  std::vector<ftxui::Element> generate_content();
  std::string generate_infobar();
  ftxui::Element render();
};
