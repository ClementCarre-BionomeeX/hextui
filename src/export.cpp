#include "export.h"

#include <cctype>
#include <iomanip>
#include <sstream>

namespace {

constexpr char kBase64Alphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

// Wrap generated source at a width that stays readable when pasted.
constexpr size_t kBytesPerLine = 12;

std::string hex_byte(uint8_t byte) {
  std::ostringstream oss;
  oss << std::setw(2) << std::setfill('0') << std::hex
      << static_cast<int>(byte);
  return oss.str();
}

std::string as_plain_hex(const std::vector<uint8_t> &bytes) {
  std::ostringstream out;
  for (size_t i = 0; i < bytes.size(); ++i) {
    if (i > 0) {
      out << ' ';
    }
    out << hex_byte(bytes[i]);
  }
  return out.str();
}

std::string as_c_array(const std::vector<uint8_t> &bytes) {
  std::ostringstream out;
  out << "static const unsigned char data[" << bytes.size() << "] = {\n";
  for (size_t i = 0; i < bytes.size(); ++i) {
    if (i % kBytesPerLine == 0) {
      out << "    ";
    }
    out << "0x" << hex_byte(bytes[i]) << ",";
    out << ((i % kBytesPerLine == kBytesPerLine - 1) ? "\n" : " ");
  }
  if (bytes.empty() || bytes.size() % kBytesPerLine != 0) {
    out << "\n";
  }
  out << "};\n";
  return out.str();
}

std::string as_python(const std::vector<uint8_t> &bytes) {
  std::ostringstream out;
  out << "data = bytes([\n";
  for (size_t i = 0; i < bytes.size(); ++i) {
    if (i % kBytesPerLine == 0) {
      out << "    ";
    }
    out << "0x" << hex_byte(bytes[i]) << ",";
    out << ((i % kBytesPerLine == kBytesPerLine - 1) ? "\n" : " ");
  }
  if (bytes.empty() || bytes.size() % kBytesPerLine != 0) {
    out << "\n";
  }
  out << "])\n";
  return out.str();
}

} // namespace

std::string base64_encode(const unsigned char *data, size_t size) {
  std::string out;
  if (data == nullptr || size == 0) {
    return out;
  }
  out.reserve(((size + 2) / 3) * 4);

  size_t i = 0;
  while (i + 2 < size) {
    const uint32_t triple =
        (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8) | data[i + 2];
    out += kBase64Alphabet[(triple >> 18) & 0x3F];
    out += kBase64Alphabet[(triple >> 12) & 0x3F];
    out += kBase64Alphabet[(triple >> 6) & 0x3F];
    out += kBase64Alphabet[triple & 0x3F];
    i += 3;
  }

  const size_t remaining = size - i;
  if (remaining == 1) {
    const uint32_t triple = uint32_t(data[i]) << 16;
    out += kBase64Alphabet[(triple >> 18) & 0x3F];
    out += kBase64Alphabet[(triple >> 12) & 0x3F];
    out += "==";
  } else if (remaining == 2) {
    const uint32_t triple =
        (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8);
    out += kBase64Alphabet[(triple >> 18) & 0x3F];
    out += kBase64Alphabet[(triple >> 12) & 0x3F];
    out += kBase64Alphabet[(triple >> 6) & 0x3F];
    out += '=';
  }
  return out;
}

std::string format_bytes(const std::vector<uint8_t> &bytes,
                         ExportFormat format) {
  switch (format) {
  case ExportFormat::CArray:
    return as_c_array(bytes);
  case ExportFormat::Python:
    return as_python(bytes);
  case ExportFormat::Base64:
    return base64_encode(bytes.data(), bytes.size());
  case ExportFormat::Hex:
    break;
  }
  return as_plain_hex(bytes);
}

const char *export_format_name(ExportFormat format) {
  switch (format) {
  case ExportFormat::CArray:
    return "c";
  case ExportFormat::Python:
    return "python";
  case ExportFormat::Base64:
    return "base64";
  case ExportFormat::Hex:
    break;
  }
  return "hex";
}

ExportFormat next_export_format(ExportFormat format) {
  switch (format) {
  case ExportFormat::Hex:
    return ExportFormat::CArray;
  case ExportFormat::CArray:
    return ExportFormat::Python;
  case ExportFormat::Python:
    return ExportFormat::Base64;
  case ExportFormat::Base64:
    break;
  }
  return ExportFormat::Hex;
}

bool parse_export_format(const std::string &name, ExportFormat &out) {
  std::string lowered;
  lowered.reserve(name.size());
  for (char c : name) {
    lowered += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }

  if (lowered == "hex") {
    out = ExportFormat::Hex;
  } else if (lowered == "c") {
    out = ExportFormat::CArray;
  } else if (lowered == "python" || lowered == "py") {
    out = ExportFormat::Python;
  } else if (lowered == "base64" || lowered == "b64") {
    out = ExportFormat::Base64;
  } else {
    return false;
  }
  return true;
}
