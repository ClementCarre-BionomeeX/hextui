#include "theme.h"

#include <algorithm>
#include <cctype>
#include <map>

namespace {

std::string lower(const std::string &text) {
  std::string out = text;
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return out;
}

int hex_digit(unsigned char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

using ftxui::Color;

const std::map<std::string, Color> &palette() {
  static const std::map<std::string, Color> colours = {
      {"default", Color::Default},
      {"black", Color::Black},
      {"blue", Color::Blue},
      {"bluelight", Color::BlueLight},
      {"cyan", Color::Cyan},
      {"cyanlight", Color::CyanLight},
      {"green", Color::Green},
      {"greenlight", Color::GreenLight},
      {"graydark", Color::GrayDark},
      {"graylight", Color::GrayLight},
      {"magenta", Color::Magenta},
      {"magentalight", Color::MagentaLight},
      {"purple", Color::Purple},
      {"red", Color::Red},
      {"redlight", Color::RedLight},
      {"white", Color::White},
      {"yellow", Color::Yellow},
      {"yellowlight", Color::YellowLight},
  };
  return colours;
}

} // namespace

bool parse_colour(const std::string &name, ftxui::Color &out) {
  if (name.empty()) {
    return false;
  }

  if (name[0] == '#') {
    if (name.size() != 7) {
      return false;
    }
    int component[6];
    for (size_t i = 0; i < 6; ++i) {
      component[i] = hex_digit(static_cast<unsigned char>(name[i + 1]));
      if (component[i] < 0) {
        return false;
      }
    }
    out = ftxui::Color::RGB(
        static_cast<uint8_t>(component[0] * 16 + component[1]),
        static_cast<uint8_t>(component[2] * 16 + component[3]),
        static_cast<uint8_t>(component[4] * 16 + component[5]));
    return true;
  }

  const auto found = palette().find(lower(name));
  if (found == palette().end()) {
    return false;
  }
  out = found->second;
  return true;
}

ftxui::Color colour_or(const std::string &name, ftxui::Color fallback) {
  ftxui::Color parsed = fallback;
  return parse_colour(name, parsed) ? parsed : fallback;
}

const std::vector<std::string> &theme_colour_names() {
  static const std::vector<std::string> names = [] {
    std::vector<std::string> out;
    for (const auto &entry : palette()) {
      out.push_back(entry.first);
    }
    return out;
  }();
  return names;
}
