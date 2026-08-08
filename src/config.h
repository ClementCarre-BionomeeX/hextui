#pragma once

#include "export.h"
#include "inspect.h"
#include "theme.h"

#include <cstddef>
#include <string>
#include <vector>

// Settings read once at startup.
//
// Everything here has a working default, so an absent config file is the
// normal case rather than a missing dependency. A file that is present but
// wrong is different: unknown keys and unusable values are collected in
// `warnings` and reported, because a setting silently ignored is worse than
// one that was never written.
//
// The environment still wins over the file for the two directories. That is
// the usual precedence and it keeps `HEXTUI_NOTES=... hextui f` working as a
// one-off override of whatever the file says.
struct Config {
  size_t columns = 4;
  size_t words = 4;

  bool colour = true;
  bool entropy = false;
  bool minimap = false;

  // Map files instead of reading a window at a time. On by default; turning
  // it off is for filesystems where mmap behaves unlike a plain read.
  bool mmap = true;

  Endianness endianness = Endianness::Little;
  NumberBase base = NumberBase::Decimal;
  ExportFormat export_format = ExportFormat::Hex;

  // Empty means "leave whatever the environment and the built-in defaults
  // say"; these are not paths hextui invents.
  std::string formats_dir;
  std::string notes_dir;

  Theme theme;

  // One line per thing that could not be used, in file order.
  std::vector<std::string> warnings;

  bool ok() const { return warnings.empty(); }
};

// Where the config lives: $HEXTUI_CONFIG, else $XDG_CONFIG_HOME/hextui/
// config.yaml, else $HOME/.config/hextui/config.yaml. "" when none of those
// are set.
std::string config_path();

// Parses `text`. Never fails outright: a document that will not parse at all
// comes back as the defaults with one warning saying so.
Config parse_config(const std::string &text);

// Reads `path`. Returns false when there is no file there, which is not an
// error -- `out` is left holding the defaults.
bool load_config_file(const std::string &path, Config &out);
