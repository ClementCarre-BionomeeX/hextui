#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

enum class Endianness { Little, Big };

// The base the inspector prints integers in.
enum class NumberBase { Decimal, Hex, Octal, Binary };

const char *number_base_name(NumberBase base);
NumberBase next_number_base(NumberBase base);

// Renders `value` in `base`, sign-aware: negative values print as -<digits>
// in every base rather than as a two's-complement blob.
std::string format_unsigned(uint64_t value, NumberBase base);
std::string format_signed(int64_t value, NumberBase base);

// Decoders for the inspector pane.
//
// These take the byte order as a parameter rather than reinterpreting memory
// through a cast, so they give the same answer on a big-endian host as on a
// little-endian one. `n` is the width in bytes and must be 1, 2, 4 or 8.
uint64_t load_unsigned(const unsigned char *raw, size_t n, Endianness order);
int64_t load_signed(const unsigned char *raw, size_t n, Endianness order);
float load_float(const unsigned char *raw, Endianness order);
double load_double(const unsigned char *raw, Endianness order);

// IEEE 754 binary16, as used throughout machine-learning weight files.
float load_float16(const unsigned char *raw, Endianness order);

// Timestamps. Each returns an ISO-8601 UTC string, or an empty string when the
// value is not a plausible date — which is the common case, since most bytes
// are not timestamps and saying so is more useful than printing year 47000.
std::string format_unix_time(int64_t seconds);
std::string format_filetime(uint64_t intervals); // 100ns ticks since 1601
std::string format_dos_time(uint32_t packed);    // High word date, low word time

// 16 bytes as a canonical GUID. Microsoft stores the first three fields
// little-endian and the rest big-endian, which is what `order` selects.
std::string format_guid(const unsigned char *raw, Endianness order);

// Unsigned LEB128 (protobuf, DWARF, WebAssembly). Returns false if the
// available bytes do not contain a complete, in-range value.
bool decode_leb128(const unsigned char *raw, size_t available, uint64_t &value,
                   size_t &used);
