#pragma once

#include "hex_model.h"

#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

class HexController {
private:
  HexModel &model;

  // Consumes a keystroke destined for the `/` query or `:` command line.
  bool processSearchInput(ftxui::Event const &event);
  bool processCommandInput(ftxui::Event const &event);

  // The editing keys both prompts share: motion, deletion and history. Returns
  // true when `event` was one of them and has been applied, so each caller
  // only has to handle what is specific to it.
  bool editPrompt(LineEditor &line, History &history,
                  ftxui::Event const &event);

  // Tab at the `:` prompt.
  void completeCommand();

  // `:verify <digest>` and `:verify sums <file>`: the file against a claim
  // made somewhere else, rather than against itself.
  void verifyAgainstDigest(const std::string &argument);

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

  // Moves the cursor and records where it came from, so Ctrl-O can walk back.
  // Every deliberate long-range move goes through this; the byte-at-a-time
  // motions deliberately do not, exactly as in vim.
  void jumpTo(size_t offset);

  // Consumes the letter after `m` or `'`.
  bool processPendingMark(ftxui::Event const &event);
  bool processPendingJump(ftxui::Event const &event);

  // `]` and `[`: the next and previous boundary in the parsed structure.
  void moveToField(bool forward);

  // `d` and `D`: the next and previous byte that differs from the other file.
  void moveToDifference(bool forward);

  void computeHashes();

  // `:export` writes out the current frame, which means asking for one. The
  // controller does not own the view and should not learn to; whoever owns
  // both hands it this.
  std::function<ftxui::Element()> frame_source_;
  void writeSnapshot(const std::string &path);

public:
  explicit HexController(HexModel &model);

  void setFrameSource(std::function<ftxui::Element()> source) {
    frame_source_ = std::move(source);
  }

  bool processEvent(ftxui::Event const &event);
};
