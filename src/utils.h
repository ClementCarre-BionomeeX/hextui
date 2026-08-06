#pragma once

#include <cstdint>
#include <string>

// Decodes one UTF-16 code point into UTF-8.
//
// `cu2` is only consulted when `cu1` is a high surrogate. Unpaired surrogates
// and any other undecodable input yield "Invalid UTF-16" rather than throwing:
// the caller feeds this arbitrary file bytes, so invalid input is expected.
std::string utf16_to_utf8(uint16_t cu1, uint16_t cu2 = 0);
