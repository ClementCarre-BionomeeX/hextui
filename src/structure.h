#pragma once

#include "reader.h"

#include <cstddef>
#include <string>
#include <vector>

// One named region of a file.
//
// `depth` expresses nesting: a PNG chunk is depth 0 and its length, type, data
// and CRC are depth 1. Fields are emitted in ascending offset order, and a
// child always follows its parent, so the innermost region covering an offset
// is the last one in the list that contains it.
struct Field {
  size_t offset = 0;
  size_t length = 0;
  int depth = 0;
  std::string name;
  std::string value; // Decoded, where decoding is cheap and worth reading.
};

struct Structure {
  std::string format; // Empty when nothing was recognised.
  std::vector<Field> fields;
  std::string note; // Why the walk stopped early, when it did.

  bool empty() const { return fields.empty(); }
};

// Walks a file's container structure from its leading bytes.
//
// This is a parser, not a signature match: it follows chunk and segment
// lengths through the file. It never trusts a length it read -- every jump is
// checked against the file size -- and it gives up with a note rather than
// guessing when it meets something it cannot follow.
Structure parse_structure(const BlockReader &read, size_t file_size);

// Innermost field covering `offset`, or nullptr.
const Field *field_at(const Structure &structure, size_t offset);

// Path from the outermost field down to the innermost, e.g.
// "chunk IHDR > height". Empty when nothing covers `offset`.
std::string field_path(const Structure &structure, size_t offset);

// Start of the next / previous field, for `]` and `[`. Every depth counts, so
// these step through a chunk's parts as well as between chunks.
bool next_field_start(const Structure &structure, size_t offset, size_t &out);
bool previous_field_start(const Structure &structure, size_t offset,
                          size_t &out);
