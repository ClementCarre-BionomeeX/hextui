#include "utils.h"

#include <iterator>
#include <utf8.h>

namespace {

constexpr bool is_high_surrogate(uint16_t cu) {
  return cu >= 0xD800 && cu <= 0xDBFF;
}

constexpr bool is_low_surrogate(uint16_t cu) {
  return cu >= 0xDC00 && cu <= 0xDFFF;
}

} // namespace

std::string utf16_to_utf8(uint16_t cu1, uint16_t cu2) {
  std::u16string utf16;
  if (is_high_surrogate(cu1)) {
    if (!is_low_surrogate(cu2)) {
      return "Invalid UTF-16"; // High surrogate without its pair.
    }
    utf16 += static_cast<char16_t>(cu1);
    utf16 += static_cast<char16_t>(cu2);
  } else if (is_low_surrogate(cu1)) {
    return "Invalid UTF-16"; // Low surrogate with no preceding high one.
  } else {
    utf16 += static_cast<char16_t>(cu1);
  }

  std::string utf8;
  try {
    utf8::utf16to8(utf16.begin(), utf16.end(), std::back_inserter(utf8));
  } catch (const std::exception &) {
    return "Invalid UTF-16";
  }
  return utf8;
}
