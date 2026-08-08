#pragma once

#include <ftxui/screen/color.hpp>
#include <ftxui/screen/pixel.hpp>
#include <ftxui/screen/screen.hpp>

#include <cstdint>
#include <string>

// Turning what is on screen into a file someone else can read.
//
// A terminal screenshot is a picture of text: it cannot be searched, it does
// not survive being pasted into a bug report, and it ages badly. What is
// wanted in a report is the field tree, the offsets and the colours, as text
// that still says what it said.
//
// This is not `src/export.cpp`, which writes out the *bytes* you selected.
// This writes out the picture of them.
enum class SnapshotFormat { Html, Svg };

// Accepts "html" and "svg", case-insensitively.
bool parse_snapshot_format(const std::string &name, SnapshotFormat &out);

// Guesses from the file extension, defaulting to HTML.
SnapshotFormat snapshot_format_for(const std::string &path);

const char *snapshot_format_name(SnapshotFormat format);

// A complete, standalone document for `screen`, with no external references
// of any kind: one file you can attach to a ticket.
std::string snapshot(const ftxui::Screen &screen, SnapshotFormat format,
                     const std::string &title);

// The colour a terminal would actually paint. False for Color::Default,
// which has no value of its own -- the caller supplies the page's foreground
// or background instead.
//
// FTXUI keeps a Color's components private, so this goes through the SGR
// escape it prints, which is public and stable.
bool colour_to_rgb(const ftxui::Color &colour, bool background, uint8_t &red,
                   uint8_t &green, uint8_t &blue);
