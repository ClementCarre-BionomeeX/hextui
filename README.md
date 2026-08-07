# hextui

A vim-flavoured hex viewer for the terminal, built with
[FTXUI](https://github.com/ArthurSonzogni/ftxui).

Open a binary file and move through it with the keys you already use. The file
is watched while it is open, so writes from another process show up on their
own.

## Build

Requires CMake >= 3.16 and a C++20 compiler. FTXUI and utfcpp are fetched
automatically at configure time, so the first build needs network access.

```sh
cmake -S . -B build
cmake --build build -j
```

The binary lands at `build/hextui`. To install it system-wide:

```sh
cmake --install build            # honours CMAKE_INSTALL_PREFIX
```

## Usage

```sh
hextui <binary file>
hextui <binary file> <file to compare against>
hextui --help
hextui --version
```

## Keys

| Key | Action |
| --- | --- |
| `h` / `l`, `←` / `→` | Move one byte |
| `j` / `k`, `↓` / `↑` | Move one row |
| `w` / `b` | Next / previous word start |
| `e` | End of the current word |
| `Home` / `End` | Start / end of file |
| `g` / `G`, `Home` / `End` | Start / end of file |
| `<n>G` | Go to offset `n` |
| `Ctrl-D` / `Ctrl-U` | Half a screen down / up |
| `Ctrl-F` / `Ctrl-B` | A screen down / up |
| `zz` / `zt` / `zb` | Put the cursor row centre / top / bottom |
| `<n>` before a key | Repeat: `12l` moves 12 bytes right |
| `/` | Search (see below) |
| `n` / `N` | Next / previous match |
| `v` | Start / clear a selection |
| `y` / `Y` | Copy the selection / cycle the copy format |
| `#` | Digests of the selection, or of the file |
| `m<a-z>` / `'<a-z>` | Set a mark / jump to it |
| `''` | Back to where the last jump started |
| `Ctrl-O` / `Tab` | Back / forward along the jump list |
| `s` | Structure pane instead of the inspector |
| `]` / `[` | Next / previous field boundary |
| `d` / `D` | Next / previous differing byte |
| `:` | Command line (see below) |
| `+` / `-` | Add / remove a column |
| `Alt +` / `Alt -` | Grow / shrink the word size |
| `c` | Toggle byte-class colouring |
| `%` | Toggle the entropy ribbon |
| `M` | Toggle the minimap |
| `E` | Toggle little / big endian |
| `B` | Cycle the number base |
| `?` | Show the key map |
| `r` | Reload the file |
| `q` | Quit |

Press `?` in the program for the same list — it and `--help` are generated from
one table, so neither can go stale.

A "word" is `word_size` bytes wide (4 by default), and a row holds `columns`
words (4 by default), so the default view is 16 bytes per row.

The right-hand pane inspects the bytes under the cursor as every fixed-width
integer, float, and character type. Fields that would run past the end of the
file show `-`. `E` switches the whole pane between little- and big-endian.

## Search

`/` opens a query line accepting three forms:

| Query | Matches |
| --- | --- |
| `de ad be ef` | Those four bytes. Spaces are optional: `deadbeef` is the same. |
| `4f ?? 4f` | `??` matches any single byte — how you find a structure whose length field varies, rather than a constant. |
| `"PNG"` | The bytes of the quoted text. |

Searching covers the whole file, not just the part on screen, and wraps at the
ends. `n` and `N` step through matches and take a count, so `3n` jumps three
matches forward. Every match visible on screen is tinted.

## Commands

`:` opens a command line:

| Command | Effect |
| --- | --- |
| `:120`, `:0x1f4`, `:1f4h` | Go to an offset |
| `:$` | Go to the last byte |
| `:set columns=8`, `:set words=4` | Change the layout |
| `:w out.bin` | Write the selection — or the byte under the cursor — to a file |
| `:copy python` | Copy in that format: `hex`, `c`, `python` or `base64` |
| `:diff other.bin` | Compare against another file; bare `:diff` closes it |
| `:hash` | Digests of the selection, or of the whole file |
| `:marks` | List the marks and the jump list |
| `:h`, `:q` | Help, quit |

## Selecting and exporting

`v` anchors a selection that every motion extends; the status bar shows its
size. `y` copies it and `Y` cycles the format. Copying uses the OSC 52 escape
sequence, so it reaches your clipboard through ssh and inside multiplexers that
permit it — for anything large, `:w` is more reliable.

Nothing in hextui modifies the file you opened.

## Seeing the whole file

`%` draws an entropy ribbon down the left margin, one reading per row. Padding
reads flat, text sits in the middle, and compressed or encrypted regions run
high — which is usually how you find the payload in a file you know nothing
about. Each reading covers a 256-byte window rather than the row itself,
because sixteen bytes cannot hold enough entropy to tell text from noise.

`M` draws a minimap: the same readings, but the whole file squeezed into the
height of the screen, with the on-screen region marked. It answers "how big is
the compressed part, and where" without scrolling.

The title bar names the file's format when the leading bytes are recognisable.

## Structure

For PNG, JPEG, GIF, ELF, ZIP, RIFF (WAV/AVI/WebP) and BMP, hextui follows the
container's own lengths through the file rather than just matching a signature.
The status bar names the field under the cursor — `chunk IHDR > width` — `s`
swaps the inspector for the full tree, and `]` and `[` step between field
boundaries. In an ELF the sections are named from its string table, so you can
see where `.text` starts and ends.

The lengths come out of the file, so a corrupt or hostile file will hand the
parser nonsense. Every offset is checked against the file size, no field is
ever reported for bytes that are not there, and a walk that cannot continue
says why and stops rather than guessing.

## Comparing two files

```sh
hextui a.bin b.bin
```

or `:diff b.bin` while running. Differing bytes are highlighted, the status bar
counts the ones on screen, the inspector gains the other file's byte, and `d`
and `D` step between differences across the whole file, not just the visible
part. When one file is a prefix of the other, everything past the shorter one's
end counts as differing — a truncated file differs from its original from the
truncation point on, and saying so is more useful than reporting a match.

## Digests

`#` (or `:hash`) shows CRC-32, MD5, SHA-1 and SHA-256 of the selection, or of
the whole file when nothing is selected. They are computed in one streaming
pass, so hashing a large file does not mean loading it.

## Marks

`m` followed by a letter sets a mark; `'` followed by the same letter returns
to it, and marked rows show the letter beside the offset. Every long-range move
records where it came from, so `Ctrl-O` and `Tab` walk back and forth through
that history and `''` returns to where the last jump started. `:marks` lists
the lot.

## Colours

Bytes are coloured by class, so a file's structure is visible before you read
any single value: nulls are grey, whitespace green, printable ASCII cyan,
control bytes magenta, and anything with the high bit set yellow. Press `c` for
plain white.

## Tests

```sh
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Pass `-DHEXTUI_BUILD_TESTS=OFF` to skip building them.

## Changelog

See [CHANGELOG.md](CHANGELOG.md).

## License

GPL-3.0. See [LICENSE](LICENSE).
