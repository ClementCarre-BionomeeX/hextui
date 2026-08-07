#pragma once

#include "reader.h"

#include <cstddef>

// Comparing two files byte by byte.
//
// Where the files are different lengths, every offset past the end of the
// shorter one counts as a difference: a truncated file differs from its
// original from the truncation point on, and saying so is more useful than
// stopping.

struct DiffFile {
  BlockReader read;
  size_t size = 0;
};

// First differing offset at or after `from`. False when the two are identical
// from there to the end of both.
bool next_difference(const DiffFile &a, const DiffFile &b, size_t from,
                     size_t &out);

// Last differing offset strictly before `before`. False when there is none.
bool previous_difference(const DiffFile &a, const DiffFile &b, size_t before,
                         size_t &out);

// Differing bytes within [start, start + length). Used per frame for the
// status line, so it reads one block and nothing more.
size_t count_differences(const DiffFile &a, const DiffFile &b, size_t start,
                         size_t length);
