# Changelog

All notable changes to this project are documented here. This project follows
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.2.0] - 2026-08-06

Reading features. hextui was previously something you could look at a file
with; this release is about finding things in one.

### Added

- **`?` opens a key map.** A modal overlay listing every binding. It and
  `--help` render the same table (`src/keymap.h`), so the two cannot drift
  apart — a test enforces that every key the controller handles appears there.
- **An address gutter.** Each row is now prefixed with its offset, the one
  thing every other hex viewer has that hextui did not.
- **A column ruler.** A header row numbering the byte positions across a row.
- **Search.** `/` accepts hex bytes (`de ad be ef`), single-byte wildcards
  (`4f ?? 4f`) or quoted text (`"PNG"`); `n` and `N` walk the matches, taking a
  count prefix. Searching scans the whole file rather than the resident window,
  wraps at the ends, and tints every match visible on screen.
- **Byte-class colouring.** Nulls, whitespace, printable ASCII, control bytes
  and high bytes each get a colour, so the structure of a file is visible
  before you read a value. On by default; `c` toggles it.
- **An endianness toggle.** `E` switches the inspector between little- and
  big-endian. Every multi-byte field was previously decoded native-endian,
  which silently meant little-endian, so every big-endian format — PNG, JPEG,
  and effectively every network protocol — was being reported incorrectly.
- **Continuous integration.** GCC and Clang on Linux, Clang on macOS, plus
  AddressSanitizer/UBSan and ThreadSanitizer jobs.
- The status bar shows the cursor offset in hex as well as decimal.

### Changed

- The file watcher uses inotify on Linux instead of polling, so external
  writes appear immediately rather than up to 500 ms later. The poll remains
  as a fallback on other platforms and as a safety net when a watch is lost to
  a rename. Quitting stays instant via an eventfd.
- Byte-order handling moved out of the view into `src/inspect.h`, where it is
  decided arithmetically rather than by reinterpreting memory — the decoders
  now give the same answers on a big-endian host.

## [0.1.0] - 2026-08-06

First versioned release. Everything before this point was untagged.

### Fixed

- Opening a file containing an unpaired UTF-16 surrogate (two bytes such as
  `00 D8`, common in arbitrary binaries) aborted the process and left the
  terminal in raw mode. `utf8::utf16to8` was called outside the `try` block
  meant to guard it, so the `catch` clause guarded nothing.
- Passing a missing file aborted with a raw `std::filesystem_error` dump.
  Missing files, directories and unreadable files now report a clean error and
  exit 1.
- Empty files underflowed `file_size - 1` to `SIZE_MAX` and displayed a
  20-digit size.
- The byte inspector `memcpy`'d up to 8 bytes bounds-checked only against the
  file size, so it could read past the end of the loaded buffer.
- The file-watcher thread could resize (and reallocate) the data vector while
  the render thread was indexing into it. All state shared between the two is
  now behind a mutex.
- `file_size` was captured once at startup, so a file that grew or shrank while
  open kept reporting the stale size.
- `moveRight()` could overflow `cursor + amount` and wrap the cursor backwards.
- The watcher thread was started before `HexModel::screen` was bound, so an
  early callback dereferenced an uninitialised reference.
- `w`, `b` and `e` read the cursor once before their repeat loop, so a count
  reapplied the same distance each iteration: from an unaligned start, `3w`
  moved 3+3+3 bytes instead of walking to successive word boundaries.
- The chunk size was computed as `pow(2, log(n)/log(2))` — an identity with
  float truncation error (320 became 319) rather than the intended
  power-of-two rounding. Now uses `std::bit_ceil`.

### Changed

- Upgraded FTXUI from v5.0.0 to v7.0.3 and utfcpp from v3.2.1 to v4.1.1.
- Raised `cmake_minimum_required` from 3.10 to 3.16, ahead of CMake 4.x
  dropping compatibility with the older value.
- `adjustViewport()` no longer re-reads the file from disk on every frame; the
  chunk size is reloaded only when it actually changes.
- Quitting no longer waits out the watcher thread's 500 ms poll interval.
- `Home`/`End` use the named FTXUI events, with the raw CSI sequences kept as a
  fallback.
- Builds with `-Wall -Wextra`, links `Threads::Threads` rather than a raw
  `pthread`, and defaults to a Release build.

### Added

- `--help` and `--version`.
- A README documenting the keybindings, which previously existed only in
  `hex_controller.cpp`.
- A test suite (`ctest --test-dir build`) covering the fixes above, clean under
  ThreadSanitizer and AddressSanitizer/UBSan.

### Removed

- The unused `Command` stub, which was not part of the build.
