#pragma once

#include <cstddef>
#include <iosfwd>
#include <string>

// Viewing something that arrived down a pipe.
//
// A hex viewer built on a windowed reader needs to seek, and a pipe cannot.
// So `hextui -` spools standard input to a temporary file first and opens
// that. The cost is honest and bounded: the data has to land somewhere before
// it can be scrolled backwards through.
class SpooledInput {
public:
  SpooledInput() = default;
  ~SpooledInput();

  SpooledInput(const SpooledInput &) = delete;
  SpooledInput &operator=(const SpooledInput &) = delete;

  // Copies `in` to a temporary file. False with a reason in `error`.
  bool capture(std::istream &in, std::string &error);

  const std::string &path() const { return path_; }
  bool active() const { return !path_.empty(); }
  size_t bytes() const { return bytes_; }

private:
  std::string path_;
  size_t bytes_ = 0;
};

// Points stdin back at the terminal after it has been drained.
//
// Without this the program has no keyboard: stdin is the exhausted pipe, and
// every keystroke the user makes goes nowhere. Returns false with a reason if
// there is no controlling terminal to return to.
bool reattach_terminal(std::string &error);
