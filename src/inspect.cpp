#include "inspect.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <limits>
#include <sstream>

namespace {

// Copies `n` bytes into host order, so the trailing memcpy is meaningful
// whichever way round this machine happens to be.
template <typename T> T load_native(const unsigned char *raw, Endianness order) {
  unsigned char tmp[sizeof(T)];
  std::memcpy(tmp, raw, sizeof(T));

  const bool want_little = (order == Endianness::Little);
  const bool host_little = (std::endian::native == std::endian::little);
  if (want_little != host_little) {
    std::reverse(tmp, tmp + sizeof(T));
  }

  T value{};
  std::memcpy(&value, tmp, sizeof(T));
  return value;
}

} // namespace

uint64_t load_unsigned(const unsigned char *raw, size_t n, Endianness order) {
  uint64_t value = 0;
  for (size_t i = 0; i < n; ++i) {
    // Walk from the most significant byte to the least.
    const size_t index = (order == Endianness::Little) ? (n - 1 - i) : i;
    value = (value << 8) | static_cast<uint64_t>(raw[index]);
  }
  return value;
}

int64_t load_signed(const unsigned char *raw, size_t n, Endianness order) {
  uint64_t value = load_unsigned(raw, n, order);

  if (n < sizeof(uint64_t) && n > 0) {
    const uint64_t sign_bit = uint64_t{1} << (n * 8 - 1);
    if (value & sign_bit) {
      value |= ~((uint64_t{1} << (n * 8)) - 1); // Sign-extend.
    }
  }
  // Well defined as a modular conversion since C++20.
  return static_cast<int64_t>(value);
}

float load_float(const unsigned char *raw, Endianness order) {
  return load_native<float>(raw, order);
}

double load_double(const unsigned char *raw, Endianness order) {
  return load_native<double>(raw, order);
}

float load_float16(const unsigned char *raw, Endianness order) {
  const uint16_t bits = static_cast<uint16_t>(load_unsigned(raw, 2, order));

  const uint16_t sign = (bits >> 15) & 0x1;
  const uint16_t exponent = (bits >> 10) & 0x1F;
  const uint16_t mantissa = bits & 0x3FF;

  float value = 0.0f;
  if (exponent == 0) {
    // Subnormal (or zero): no implicit leading 1.
    value = std::ldexp(static_cast<float>(mantissa), -24);
  } else if (exponent == 0x1F) {
    value = mantissa ? std::numeric_limits<float>::quiet_NaN()
                     : std::numeric_limits<float>::infinity();
  } else {
    value = std::ldexp(static_cast<float>(mantissa + 1024), exponent - 25);
  }
  return sign ? -value : value;
}

// --------------------------------------------------------------------------
// Bases
// --------------------------------------------------------------------------

const char *number_base_name(NumberBase base) {
  switch (base) {
  case NumberBase::Hex:
    return "hex";
  case NumberBase::Octal:
    return "oct";
  case NumberBase::Binary:
    return "bin";
  case NumberBase::Decimal:
    break;
  }
  return "dec";
}

NumberBase next_number_base(NumberBase base) {
  switch (base) {
  case NumberBase::Decimal:
    return NumberBase::Hex;
  case NumberBase::Hex:
    return NumberBase::Binary;
  case NumberBase::Binary:
    return NumberBase::Octal;
  case NumberBase::Octal:
    break;
  }
  return NumberBase::Decimal;
}

std::string format_unsigned(uint64_t value, NumberBase base) {
  if (base == NumberBase::Decimal) {
    return std::to_string(value);
  }

  if (base == NumberBase::Binary) {
    if (value == 0) {
      return "0b0";
    }
    std::string digits;
    while (value > 0) {
      digits += static_cast<char>('0' + (value & 1));
      value >>= 1;
    }
    std::reverse(digits.begin(), digits.end());
    return "0b" + digits;
  }

  std::ostringstream out;
  if (base == NumberBase::Hex) {
    out << "0x" << std::hex << value;
  } else {
    out << "0o" << std::oct << value;
  }
  return out.str();
}

std::string format_signed(int64_t value, NumberBase base) {
  if (base == NumberBase::Decimal) {
    return std::to_string(value);
  }
  if (value < 0) {
    // Negate through uint64_t so INT64_MIN does not overflow.
    const uint64_t magnitude = ~static_cast<uint64_t>(value) + 1;
    return "-" + format_unsigned(magnitude, base);
  }
  return format_unsigned(static_cast<uint64_t>(value), base);
}

// --------------------------------------------------------------------------
// Timestamps
// --------------------------------------------------------------------------

namespace {

// Anything outside 1970..2100 is treated as "these bytes are not a date".
constexpr int64_t kLatestPlausible = 4102444800LL; // 2100-01-01T00:00:00Z

std::string iso8601(int64_t seconds) {
  const std::time_t t = static_cast<std::time_t>(seconds);
  std::tm parts{};
#if defined(_WIN32)
  if (gmtime_s(&parts, &t) != 0) {
    return "";
  }
#else
  if (gmtime_r(&t, &parts) == nullptr) {
    return "";
  }
#endif

  char buffer[32];
  if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &parts) == 0) {
    return "";
  }
  return buffer;
}

} // namespace

std::string format_unix_time(int64_t seconds) {
  if (seconds < 0 || seconds >= kLatestPlausible) {
    return "";
  }
  return iso8601(seconds);
}

std::string format_filetime(uint64_t intervals) {
  // 100ns ticks since 1601-01-01; 11644473600s separates that from the epoch.
  constexpr uint64_t kTicksPerSecond = 10000000ULL;
  constexpr int64_t kEpochDelta = 11644473600LL;

  const int64_t seconds =
      static_cast<int64_t>(intervals / kTicksPerSecond) - kEpochDelta;
  if (seconds < 0 || seconds >= kLatestPlausible) {
    return "";
  }
  return iso8601(seconds);
}

std::string format_dos_time(uint32_t packed) {
  const uint16_t date = static_cast<uint16_t>(packed >> 16);
  const uint16_t time = static_cast<uint16_t>(packed & 0xFFFF);

  const int year = 1980 + ((date >> 9) & 0x7F);
  const int month = (date >> 5) & 0x0F;
  const int day = date & 0x1F;
  const int hour = (time >> 11) & 0x1F;
  const int minute = (time >> 5) & 0x3F;
  const int second = (time & 0x1F) * 2;

  if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 ||
      minute > 59 || second > 59) {
    return "";
  }

  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02dZ", year,
                month, day, hour, minute, second);
  return buffer;
}

std::string format_guid(const unsigned char *raw, Endianness order) {
  const uint64_t d1 = load_unsigned(raw, 4, order);
  const uint64_t d2 = load_unsigned(raw + 4, 2, order);
  const uint64_t d3 = load_unsigned(raw + 6, 2, order);

  char buffer[48];
  std::snprintf(buffer, sizeof(buffer),
                "%08llx-%04llx-%04llx-%02x%02x-%02x%02x%02x%02x%02x%02x",
                static_cast<unsigned long long>(d1),
                static_cast<unsigned long long>(d2),
                static_cast<unsigned long long>(d3), raw[8], raw[9], raw[10],
                raw[11], raw[12], raw[13], raw[14], raw[15]);
  return buffer;
}

bool decode_leb128(const unsigned char *raw, size_t available, uint64_t &value,
                   size_t &used) {
  uint64_t result = 0;
  unsigned shift = 0;

  for (size_t i = 0; i < available; ++i) {
    const unsigned char byte = raw[i];
    if (shift >= 64) {
      return false; // Would overflow a 64-bit result.
    }
    result |= static_cast<uint64_t>(byte & 0x7F) << shift;

    if ((byte & 0x80) == 0) {
      value = result;
      used = i + 1;
      return true;
    }
    shift += 7;
  }
  return false; // Ran out of bytes before the terminator.
}
