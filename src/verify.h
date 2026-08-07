#pragma once

#include "reader.h"
#include "structure.h"

#include <cstdint>
#include <string>
#include <vector>

// Checking the checksums a file declares about itself.
//
// The parsers already locate the CRC field in a PNG chunk and a ZIP entry, and
// hextui can already compute a CRC-32. Comparing the two turns the structure
// pane from a description into a test: a mismatch is the fastest way to find
// where a file is actually damaged, and a match is how you confirm you have
// identified a record's boundaries rather than merely guessed them plausibly.
struct ChecksumCheck {
  size_t offset = 0; // Where the stored checksum sits.
  size_t covers_begin = 0;
  size_t covers_end = 0; // Exclusive.
  std::string name;
  uint32_t stored = 0;
  uint32_t computed = 0;

  bool ok() const { return stored == computed; }
};

// Every checksum in `structure` that can be recomputed from the file alone.
//
// Deliberately not everything a format declares: a ZIP entry's CRC covers the
// *uncompressed* data, so it is only checkable for stored entries, and a gzip
// trailer is never checkable without inflating. Those are skipped rather than
// reported as passing.
std::vector<ChecksumCheck> verify_checksums(const Structure &structure,
                                            const BlockReader &read,
                                            size_t file_size);

// One-line summary for the status bar.
std::string checksum_summary(const std::vector<ChecksumCheck> &checks);
