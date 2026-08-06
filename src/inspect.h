#pragma once

#include <cstddef>
#include <cstdint>

enum class Endianness { Little, Big };

// Decoders for the inspector pane.
//
// These take the byte order as a parameter rather than reinterpreting memory
// through a cast, so they give the same answer on a big-endian host as on a
// little-endian one. `n` is the width in bytes and must be 1, 2, 4 or 8.
uint64_t load_unsigned(const unsigned char *raw, size_t n, Endianness order);
int64_t load_signed(const unsigned char *raw, size_t n, Endianness order);
float load_float(const unsigned char *raw, Endianness order);
double load_double(const unsigned char *raw, Endianness order);
