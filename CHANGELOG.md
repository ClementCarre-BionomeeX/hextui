# Changelog

All notable changes to this project are documented here. This project follows
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.4.0] - 2026-08-07

Still reading, and still nothing here modifies the file you opened. This
release is about the questions you ask of a file you did not write: what are
these bytes, where have I been, and is this the same file as that one.

### Added

- **Structure overlays.** The container formats are parsed rather than merely
  recognised: PNG, JPEG, GIF, ELF, ZIP, RIFF (WAV/AVI/WebP) and BMP. `s` swaps
  the inspector for a structure pane, `]` and `[` step between field
  boundaries, and the status bar always names the field under the cursor —
  `chunk IHDR > width` — which is the answer you actually wanted from a hex
  dump. ELF sections are named from the string table, so `.text` and `.rodata`
  are labelled where they start.

  The parsers follow lengths read out of the file, which means the file gets to
  lie to them. Every jump is checked against the file size, a field is never
  emitted for bytes that are not there, and a walk that cannot continue stops
  with a note saying why instead of guessing.
- **Marks and a jump list.** `m<a-z>` sets a mark, `'<a-z>` returns to it, and
  marked rows show the letter beside the offset. Every long-range move —
  a search, `G`, `:120`, a mark, a diff step — records where it came from, so
  `Ctrl-O` and `Tab` walk back and forth along that history and `''` returns to
  where the last jump started. `:marks` lists both.
- **Comparing two files.** `hextui a.bin b.bin`, or `:diff other.bin` while
  running. Differing bytes are highlighted, the status bar counts the ones on
  screen, the inspector gains the other file's byte, and `d` / `D` step between
  differences across the whole file. A file that is a prefix of the other
  differs from the shorter one's length on, which is reported rather than
  called equal.
- **A minimap**, on `M`: the whole file as one column of entropy readings, with
  the on-screen region marked, so it doubles as a scrollbar that shows where
  the interesting parts are.
- **Digests**, on `#` or `:hash`: CRC-32, MD5, SHA-1 and SHA-256 of the
  selection, or of the whole file when nothing is selected. Computed in a
  streaming pass rather than by loading the file, and written out rather than
  pulled in — linking OpenSSL to answer "is this the file I think it is" would
  be a poor trade. All four are checked against the published test vectors.

### Fixed

- The viewport was laid out for one more row than the screen could show, for
  one frame after startup or a resize. The first box the layout measures is the
  full-screen loading frame, which is taller than the data pane by the title
  and status bars, so the first real frame was drawn too tall and quietly
  clipped. It went unnoticed while nothing was scaled to the viewport height;
  the minimap made it visible, drawing a map of the whole file whose last rows
  fell off the bottom of the screen. The layout now settles immediately.

## [0.3.0] - 2026-08-06

More reading. Editing is still deliberately absent: nothing here modifies the
file you opened.

### Added

- **A `:` command line.** `:120` and `:0x1f4` jump to an offset, `:$` goes to
  the last byte, `:set columns=8` and `:set words=4` change the layout,
  `:w <file>` writes bytes out, `:copy <format>` puts them on the clipboard,
  and `:q` quits. Search landed in 0.2.0 without its counterpart — being handed
  an offset from a spec and having no way to go there.
- **The rest of the vim vocabulary.** `g` and `G` for the ends of the file,
  `<n>G` for an absolute offset, `Ctrl-D`/`Ctrl-U` for half a screen,
  `Ctrl-F`/`Ctrl-B` (and PageUp/PageDown) for a whole one, and `zz`/`zt`/`zb`
  to place the cursor row in the viewport.
- **File-format detection.** The leading bytes are matched against ~40
  signatures and the result is named in the title bar. ELF additionally reports
  its word size and byte order, which is precisely what tells you how to set
  the inspector.
- **An entropy ribbon**, toggled with `%`. One reading per row, measured over a
  256-byte window rather than the row itself — a 16-byte sample can hold at
  most 4 bits, so per-row readings put text and random data in the same bucket.
  Padding reads flat, text mid, compressed and encrypted data high.
- **Selection and export.** `v` anchors a range that every existing motion
  extends; `y` copies it, `Y` cycles the format, and `:w` carves it to a file.
  Formats are plain hex, a C array, a Python `bytes` literal, and base64.
  Copying uses OSC 52, so it works over ssh.
- **More inspector rows**: float16, LEB128 with its width, Unix / Windows
  FILETIME / DOS timestamps, and GUIDs in the Microsoft mixed-endian layout.
  Timestamps outside 1970-2100 print `-`, because most bytes are not dates and
  saying so is more useful than printing year 47000.
- **A number-base toggle** on `B`: decimal, hex, binary, octal. Negative values
  keep their sign in every base rather than appearing as a two's-complement
  blob.

### Changed

- Rows past the end of the file no longer print a gutter offset.
- A pending count prefix survives events the controller does not recognise — a
  resize or a refresh used to discard a half-typed `20` silently.
- Page scrolling derives the screen height from the reflected box instead of a
  value only the renderer sets, so it no longer depends on a frame having been
  drawn first.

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
