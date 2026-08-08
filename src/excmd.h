#pragma once

#include <cstddef>
#include <string>
#include <vector>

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
//   :export s.html  write the screen itself out, as HTML or SVG
//   :diff other.bin  compare against a second file
//   :hash         digests of the selection, or of the whole file
//   :verify                      the checksums the file declares about itself
//   :verify <hex>                check the file against a published digest
//   :verify sha256 <hex>         the same, saying which algorithm
//   :verify sums SHA256SUMS      check it against a manifest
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
  Snapshot,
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

// One entry per accepted verb, aliases included, so Tab can offer them.
//
// This is a second list of the same names `parse_ex` matches on, which is
// exactly the kind of pair that drifts. A test walks every name here through
// `parse_ex` and fails if one stops being a command.
struct ExVerb {
  const char *name;
  bool takes_path; // Tab should offer files rather than verbs after this one.
};

const std::vector<ExVerb> &ex_verbs();
