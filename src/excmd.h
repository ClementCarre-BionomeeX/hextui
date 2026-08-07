#pragma once

#include <cstddef>
#include <string>

// A parsed `:` command.
//
// The vocabulary is deliberately small and vim-shaped:
//   :120          go to decimal offset 120
//   :0x1f4        go to hex offset 0x1f4
//   :$            go to the last byte
//   :set columns=8
//   :set words=4
//   :w out.bin    write the selection (or the whole file) out
//   :copy python  put the selection on the clipboard in that format
//   :diff other.bin  compare against a second file
//   :hash         digests of the selection, or of the whole file
//   :marks        list the marks
//   :h            open the key map
//   :q            quit
enum class ExKind {
  Goto,
  GotoEnd,
  Set,
  Write,
  Copy,
  Diff,
  Hash,
  Marks,
  Ksy,
  Note,
  DelNote,
  Verify,
  Help,
  Quit,
  Error
};

struct ExCommand {
  ExKind kind = ExKind::Error;
  size_t offset = 0;      // Goto
  std::string name;       // Set: the option
  std::string value;      // Set: the value
  std::string argument;   // Write: path. Copy: format, possibly empty.
  std::string error;      // Error: what to show the user.
};

ExCommand parse_ex(const std::string &input);
