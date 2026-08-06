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
| `<n>` before a key | Repeat: `12l` moves 12 bytes right |
| `+` / `-` | Add / remove a column |
| `Alt +` / `Alt -` | Grow / shrink the word size |
| `r` | Reload the file |
| `q` | Quit |

A "word" is `word_size` bytes wide (4 by default), and a row holds `columns`
words (4 by default), so the default view is 16 bytes per row.

The right-hand pane inspects the bytes under the cursor as every fixed-width
integer, float, and character type. Fields that would run past the end of the
file show `-`.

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
