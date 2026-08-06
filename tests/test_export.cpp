#include "entropy.h"
#include "export.h"
#include "test_harness.h"

#include <string>
#include <vector>

namespace {

std::vector<uint8_t> bytes(const std::string &s) {
  return std::vector<uint8_t>(s.begin(), s.end());
}

std::string b64(const std::string &s) {
  return base64_encode(reinterpret_cast<const unsigned char *>(s.data()),
                       s.size());
}

} // namespace

// The RFC 4648 test vectors, including every padding case.
TEST(base64_matches_the_rfc_vectors) {
  CHECK_EQ(b64(""), std::string(""));
  CHECK_EQ(b64("f"), std::string("Zg=="));
  CHECK_EQ(b64("fo"), std::string("Zm8="));
  CHECK_EQ(b64("foo"), std::string("Zm9v"));
  CHECK_EQ(b64("foob"), std::string("Zm9vYg=="));
  CHECK_EQ(b64("fooba"), std::string("Zm9vYmE="));
  CHECK_EQ(b64("foobar"), std::string("Zm9vYmFy"));
}

TEST(base64_handles_high_bytes) {
  const unsigned char raw[] = {0xFF, 0xFE, 0xFD};
  CHECK_EQ(base64_encode(raw, 3), std::string("//79"));
}

TEST(hex_format_is_space_separated) {
  CHECK_EQ(format_bytes(bytes("\x01\xab"), ExportFormat::Hex),
           std::string("01 ab"));
  CHECK_EQ(format_bytes({}, ExportFormat::Hex), std::string(""));
}

TEST(c_and_python_formats_are_syntactically_plausible) {
  const std::string c = format_bytes(bytes("AB"), ExportFormat::CArray);
  CHECK(c.find("static const unsigned char data[2]") != std::string::npos);
  CHECK(c.find("0x41") != std::string::npos);
  CHECK(c.find("0x42") != std::string::npos);
  CHECK(c.find("};") != std::string::npos);

  const std::string py = format_bytes(bytes("AB"), ExportFormat::Python);
  CHECK(py.find("data = bytes([") != std::string::npos);
  CHECK(py.find("0x41") != std::string::npos);
  CHECK(py.find("])") != std::string::npos);
}

TEST(format_names_round_trip) {
  for (ExportFormat f : {ExportFormat::Hex, ExportFormat::CArray,
                         ExportFormat::Python, ExportFormat::Base64}) {
    ExportFormat parsed = ExportFormat::Hex;
    CHECK(parse_export_format(export_format_name(f), parsed));
    CHECK(parsed == f);
  }
}

TEST(format_parsing_accepts_aliases_and_rejects_junk) {
  ExportFormat f = ExportFormat::Hex;
  CHECK(parse_export_format("PYTHON", f));
  CHECK(f == ExportFormat::Python);
  CHECK(parse_export_format("py", f));
  CHECK(f == ExportFormat::Python);
  CHECK(parse_export_format("b64", f));
  CHECK(f == ExportFormat::Base64);

  ExportFormat before = f;
  CHECK(!parse_export_format("yaml", f));
  CHECK(f == before); // Left untouched on failure.
}

TEST(cycling_formats_returns_to_the_start) {
  ExportFormat f = ExportFormat::Hex;
  for (int i = 0; i < 4; ++i) {
    f = next_export_format(f);
  }
  CHECK(f == ExportFormat::Hex);
}

// --------------------------------------------------------------------------

TEST(entropy_is_zero_for_a_constant_run) {
  const std::vector<uint8_t> flat(256, 0x00);
  CHECK(shannon_entropy(flat.data(), flat.size()) == 0.0);
}

TEST(entropy_is_one_for_every_byte_once) {
  std::vector<uint8_t> uniform(256);
  for (size_t i = 0; i < 256; ++i) {
    uniform[i] = static_cast<uint8_t>(i);
  }
  const double e = shannon_entropy(uniform.data(), uniform.size());
  CHECK(e > 0.999 && e <= 1.0);
}

TEST(entropy_orders_padding_below_text_below_random) {
  const std::vector<uint8_t> padding(64, 0x00);
  const std::string prose =
      "the quick brown fox jumps over the lazy dog and then does it again!!";
  std::vector<uint8_t> spread(64);
  for (size_t i = 0; i < spread.size(); ++i) {
    spread[i] = static_cast<uint8_t>(i * 4);
  }

  const double a = shannon_entropy(padding.data(), padding.size());
  const double b = shannon_entropy(
      reinterpret_cast<const unsigned char *>(prose.data()), prose.size());
  const double c = shannon_entropy(spread.data(), spread.size());

  CHECK(a < b);
  CHECK(b < c);
}

TEST(entropy_of_nothing_is_zero) {
  CHECK(shannon_entropy(nullptr, 0) == 0.0);
  const uint8_t one = 0x41;
  CHECK(shannon_entropy(&one, 1) == 0.0);
}
