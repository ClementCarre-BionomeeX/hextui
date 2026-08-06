#pragma once

#include <cstddef>
#include <string>

// Largest payload we will hand to a terminal. Most implementations cap OSC 52
// somewhere around 100 KB and simply drop anything larger, so refusing loudly
// beats appearing to succeed.
constexpr size_t kClipboardLimit = 64 * 1024;

// Copies text to the terminal's clipboard using the OSC 52 escape sequence,
// which works over ssh and inside multiplexers that allow it.
//
// Writes to /dev/tty rather than stdout so it does not interleave with the
// frame FTXUI is drawing. `error` explains any failure.
bool copy_to_clipboard(const std::string &payload, std::string &error);
