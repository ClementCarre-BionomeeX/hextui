#pragma once

#include <cstdint>
#include <string>
#include <vector>

// How a selected range is rendered when it leaves the program.
enum class ExportFormat { Hex, CArray, Python, Base64 };

std::string format_bytes(const std::vector<uint8_t> &bytes,
                         ExportFormat format);

const char *export_format_name(ExportFormat format);
ExportFormat next_export_format(ExportFormat format);

// Accepts "hex", "c", "python"/"py", "base64"/"b64". Returns false on anything
// else, leaving `out` untouched.
bool parse_export_format(const std::string &name, ExportFormat &out);

std::string base64_encode(const unsigned char *data, size_t size);
