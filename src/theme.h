#pragma once

#include <ftxui/screen/color.hpp>

#include <string>
#include <vector>

// Colours, by the names a config file may use for them.
//
// This is the only place a colour name is turned into a colour. The config
// reader validates against the same function it will later be resolved by, so
// a name that loads is a name that draws -- there is no second list to drift.
struct Theme {
  // Byte classes, the scheme borrowed from hexyl.
  std::string zero = "graydark";
  std::string whitespace = "green";
  std::string printable = "cyan";
  std::string control = "magenta";
  std::string high = "yellow";

  // What is laid over them. Least specific first, as they are applied.
  std::string note = "purple";
  std::string diff = "red";
  std::string selection = "blue";
  std::string match = "yellowlight";

  // The entropy ribbon, from most to least random.
  std::string entropy_high = "red";
  std::string entropy_mid = "yellow";
  std::string entropy_low = "green";
  std::string entropy_flat = "graydark";
};

// Accepts a name from `theme_colour_names()`, case-insensitively, or an
// explicit "#rrggbb". False leaves `out` untouched.
bool parse_colour(const std::string &name, ftxui::Color &out);

// Resolves a name, falling back to `fallback` if it does not parse. For the
// draw path, where a bad name has already been reported at load time.
ftxui::Color colour_or(const std::string &name, ftxui::Color fallback);

// Every accepted name, for the error message and for tests.
const std::vector<std::string> &theme_colour_names();
