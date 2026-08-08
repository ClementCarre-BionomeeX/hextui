# Changelog

All notable changes to this project are documented here. This project follows
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.3.0] - 2026-08-08

Finishing the job the tool is actually for, and then making sure it cannot be
hurt by the files it is pointed at.

### Added

- **`:verify <digest>` checks the file against a digest published somewhere
  else.** hextui could already compute a SHA-256; what it could not do was
  tell you whether it was the right one, which left the last step — the whole
  reason for asking "is this the file it claims to be" — as a human comparing
  sixty-four hex characters by eye.

  ```
  :verify e3b0c44298fc1c14...      the algorithm comes from the length
  :verify sha256 e3b0c442...       said explicitly
  :verify sums SHA256SUMS          against a manifest
  ```

  Distinct from the bare `:verify`, which checks the checksums a file declares
  about *itself*. Pasting is enough: `SHA256: ab cd ef` and `ab:cd:ef:01` are
  both read.

  Two deliberate refusals. A digest of a length no supported algorithm
  produces is rejected as a **mistake**, not reported as a failure — telling
  someone their file is wrong when they pasted half a digest would be worse
  than saying nothing. And a manifest listing two files with the same base
  name matches neither, because picking one would be a guess.

  Manifests are the format `sha256sum`, `md5sum` and `sha1sum` write, `-b`
  markers and CRLF included. The expectations in the tests come from those
  tools rather than from hextui.

- **A fuzzing harness**, in `fuzz/`. Four targets covering everything that
  consumes untrusted bytes: the seven format parsers, the Kaitai interpreter,
  the regex engine, and the text formats read back from disk — YAML, the
  config file, the notes sidecar, checksum manifests, pasted digests and the
  `:` command line.

  With clang they are libFuzzer binaries. With any other compiler the same
  targets link a corpus-and-mutate driver, so they still build and still run.
  That fallback is not a nicety: a harness that only runs where clang is
  installed is a harness that mostly does not run, and this project has been
  bitten by exactly that shape of thing — the CI matrix that had never
  executed until 1.1.1, by which point every release since 0.5.0 had been
  quietly GCC-only.

  Beyond crashes and sanitizer reports, the targets assert the two invariants
  the rest of hextui leans on: no field may describe bytes the file does not
  have, and no regex match may exceed the cap the whole-file search overlaps
  its blocks by.

  720,000 iterations across four targets and three seeds, under ASan and
  UBSan: nothing. The harness itself was then checked by deliberately removing
  the length clamp in `structure.cpp` and confirming it died — a fuzzer that
  never fails may not be doing anything.

- CI runs each target for a minute on every push, and keeps any crashing input
  as an artifact.

## [1.2.0] - 2026-08-08

Eight things, and the theme running through them is that hextui had grown a
lot of features reachable only through a prompt that had never been improved.

Editing is no longer on the roadmap. Earlier releases said it was next; this
one says it is not. hextui is for checking that a file is what it claims to
be, and the value of that is partly that it cannot damage what it is pointed
at.

### Added

- **A real line editor at the `:` and `/` prompts.** Both were a
  `std::string` you could only append to and backspace from — there was no
  cursor position at all, so a typo near the start of a long `:note` cost you
  the whole line. Now: a caret, arrows, Home/End (and `Ctrl-A`/`Ctrl-E`),
  `Ctrl-Left`/`Ctrl-Right` by words, `Ctrl-W`, `Ctrl-U`, `Ctrl-K`. Word
  motion treats `/` as a boundary, which is what makes fixing the middle of a
  path possible.
- **History on `Up` and `Down`.** De-duplicated and bounded, and the
  half-typed line comes back if you walk past the newest entry — so `Up` is a
  key you can press speculatively. Search patterns persist into the sidecar
  beside the file: the pattern that found something in this binary is a
  finding about this binary. Commands do not, because `:set columns=8` says
  nothing about the file it was typed at.
- **Tab completion** for command names, and for file names after the commands
  that take one. A completion always comes back in the form it was typed, so
  accepting one cannot silently rewrite `~/x` into an absolute path.
- **Regular expressions on `/`**, written `re:`. `re:https?://[a-z./]+` pulls
  every URL out of a binary without leaving the viewer for `strings`.

  Not `std::regex`, and not a backtracker. `src/regexp.cpp` is a Pike VM: it
  runs every alternative in lockstep, so matching is linear in the size of the
  input and **no pattern can make hextui hang** — which matters for a program
  routinely pointed at files someone else produced. `(a+)+b` over 50,000
  bytes takes 4 ms; Python's `re` needs about a second at 24 bytes.

  There are no backreferences and no lookaround; those are exactly what would
  forfeit the linear bound. `^` and `$` are the start and end of the *file*,
  because a binary has no lines. Checked against Python's `re` on 36,000
  generated pattern/subject pairs plus 62 hand-picked cases, with no
  disagreements.
- **The help overlay has pages**, turned with `<` and `>` (or the arrow keys).
  Three subjects: the key map, a short tutorial on searching with a regular
  expression, and a cheat sheet for the syntax — so the language search just
  gained is explained where you are, rather than only in the manual.

  The regex pages and the manual's SEARCH section are generated from the same
  table. That section used to be a hand-written paragraph listing the same
  syntax, which is exactly the pair that drifts; the key table was made a
  single source of truth in 0.2.0 after the keys had already drifted out of
  the documentation once.

  Pages are split against the *measured* height of the terminal. This fixed
  something nobody had noticed: the key map had already outgrown a 48-row
  window, so its last sections — and the line saying more pages existed —
  were being clipped away silently.
- **A config file** at `$XDG_CONFIG_HOME/hextui/config.yaml`: layout,
  inspector defaults, the directories that were previously environment-only,
  whether to map files, and every colour hextui draws with. Parsed by the
  YAML reader already in the tree, so no new dependency.

  A setting that cannot be used is *reported*, naming the key and the
  problem — unknown keys included. A misspelt `collumns` doing nothing at
  all, silently, is the most annoying way for a config file to behave. The
  environment still wins over the file.
- **`:export file.html`** writes the screen itself out — colours, structure
  pane, annotations, cursor — as a standalone document with nothing to fetch.
  `.svg` produces SVG. This is the picture; `:w` and `:copy` remain the ones
  that write out the bytes.
- **`P` draws the whole file as one picture**, along a Hilbert curve in
  half-block characters, coloured by the same byte classes as the dump. A ZIP,
  a bitmap and an encrypted blob are recognisable at a glance. The curve was
  checked against an independently written recursive implementation across
  21,844 points before being trusted — the minimap in 0.4.0 shipped
  mis-scaled and was caught the same way.

### Changed

- **Files are memory-mapped.** The three-chunk window is gone wherever a
  mapping is possible. Measured on 256 MiB: searching is 4% faster (it was
  always CPU-bound), whole-file sweeps are 3× faster, and scattered reads are
  **16×** faster, because the old window threw itself away on every jump.

  Reading past the end of a mapping raises `SIGBUS` rather than returning an
  error, and hextui watches files precisely because they move underneath it.
  Reads therefore run under a guard and come back short instead. The guard is
  proved, not assumed: the same truncate-then-read with a plain `mmap` dies
  with a bus error.

  `HEXTUI_NO_MMAP=1`, or `mmap: false`, restores the old path — both as an
  escape hatch and so that path stays tested.
- The `/` prompt's hint now mentions `re:`, and the key map has a section for
  the prompt.

### Fixed

- Key names in the key map are ASCII again. Both renderers pad that column by
  byte count, so the arrow glyphs this release wanted to document would have
  misaligned every row beside them.

## [1.1.1] - 2026-08-07

The first release where CI actually ran. It found two things immediately,
both of them real.

### Fixed

- **hextui did not compile with clang.** `YamlNode` held its map entries in a
  `std::vector<std::pair<std::string, YamlNode>>`, which instantiates
  `std::pair` over `YamlNode` while `YamlNode` is still incomplete. The
  standard guarantees `std::vector` tolerates an incomplete element type and
  makes no such promise for `std::pair`; GCC accepted it anyway and clang
  rejected it, correctly. Map entries are now nodes that carry their own key,
  which is the case the standard does guarantee.

  Every release from 0.5.0 on was Linux/GCC-only as a result, and nothing said
  so, because the build matrix had never run.
- **The AddressSanitizer job could not start.** Its dependency cache key was
  built from the matrix value `address,undefined`, and `actions/cache` rejects
  a key containing a comma. The matrix now carries a separate identifier for
  the key.

## [1.1.0] - 2026-08-07

### Added

- **`-k` / `--ksy <file>` applies a Kaitai schema from the command line.**
  `:ksy` already did this at runtime and matching schemas were found by file
  extension, but neither helps when the file is named `dump.bin` and you know
  perfectly well what it is. The schema overrides both the built-in parsers and
  the search path, and the structure pane opens on it.

  A schema given this way is a stated intention, so hextui **refuses to start**
  if it cannot be read or describes nothing in the file, naming the reason —
  falling back to the built-in guess would silently give you a different answer
  from the one you asked for.

### Changed

- Argument parsing moved out of `main()` into `src/cli.cpp`, where it is
  covered by tests. Options may now appear on either side of the file names,
  `--` ends option parsing, and `-k` followed by another flag is refused as a
  forgotten argument rather than read as a schema called `--version`. A lone
  `-` is still the standard-input file rather than a malformed option.
- Running with no arguments still prints the usage and exits 1; `--help`,
  `--version` and `--man` still exit 0.

## [1.0.0] - 2026-08-07

The reading tool is finished, and says so.

There is no functional change from 0.5.1 — this release is the version number
catching up with what the program already is. Everything a hex viewer is for
is present and covered by tests: moving, searching, selecting, exporting,
inspecting, hashing, comparing, parsing structure, and remembering what you
worked out. 165 tests, clean under AddressSanitizer, UndefinedBehaviorSanitizer
and ThreadSanitizer, no warnings in project code, and installable as a package
with a manual.

What 1.0.0 commits to from here:

- **The keys are stable.** Bindings may be added; existing ones will not change
  meaning or be taken away. Where a key was awkward to reach it was given an
  alias rather than replaced, and that is the pattern going forward.
- **The command line is stable.** `:` commands may be added; the existing ones
  keep their spelling and behaviour.
- **The notes format is stable.** The sidecar written by 1.0.0 will be readable
  by later versions. It is line-oriented text on purpose, so it can be read and
  repaired by hand if that promise is ever broken.
- **Nothing modifies the file you opened.** This has been true of every release
  so far and remains true of 1.0.0. It is the next thing to change, and it will
  arrive behind undo, an atomic save, and a read-only default — not before
  them.

The one caveat worth stating plainly: the Kaitai support reads a useful subset
of the language, not all of it, and refuses what it cannot follow rather than
guessing. That boundary may move, and a schema that works today will keep
working.

## [0.5.1] - 2026-08-07

### Added

- Field navigation answers to `f`/`F` and `)`/`(` as well as `]`/`[`, and the
  digest overlay to `H` as well as `#`. On a French AZERTY layout both `[`/`]`
  and `#` are AltGr combinations, which is a poor way to spend a keystroke you
  repeat while walking a structure. The original bindings still work, so vim
  muscle memory is intact; these are additional spellings of the same two
  commands, not replacements.

## [0.5.0] - 2026-08-07

The end of the reading work. Editing is still absent, and is what comes next.

### Added

- **Kaitai Struct schemas, read at runtime.** Seven hand-written parsers were
  the right way to prove the structure pane earns its place, and the wrong way
  to reach the eighth. A `.ksy` file in the search path now adds a format
  without touching the program: `:ksy <file>` applies one directly, and
  anything matching a file's extension is used when no built-in parser
  recognises it. Schemas for ICO, MBR and TGA ship in `formats/`.

  The subset covers what describes a container: `meta`, `seq`, `types`, the
  fixed-width integer and float types, `str`/`strz`, `size`, `contents`,
  `repeat` (`expr` and `eos`), `if`, and integer expressions over
  previously-parsed fields. `instances`, `switch-on` types, bit-sized integers
  and `process` are refused with a note rather than half-applied, because a
  field tree that looks complete and is not would be worse than none. The YAML
  reader is written here too — it reads the slice of YAML that `.ksy` uses.
- **Notes that outlive the session.** `:note <text>` names the selected range,
  `:delnote` removes one, `:notes` lists them, and the annotated bytes are
  tinted with the text in the status bar. Marks are saved alongside them, so
  `ma` today is still there tomorrow. Both live in a small line-oriented text
  file under `$XDG_DATA_HOME/hextui/notes`, chosen over anything binary so it
  can be read, edited and diffed by hand.
- **Checking the checksums a file declares.** `:verify` recomputes every CRC
  the structure knows about — PNG chunk CRCs, and stored ZIP entries — and
  reports stored against computed. The structure pane marks each checksum field
  with a tick or the value it should have held. A mismatch localises damage to
  the chunk that carries it. A deflated ZIP entry is skipped rather than
  reported as passing, because checking it would mean inflating it first.
- **Reading standard input.** `hextui -` spools the pipe to a temporary file,
  reattaches the keyboard to the terminal, and removes the spool on exit. A
  windowed reader has to seek and a pipe cannot, so the copy is unavoidable;
  it is at least bounded and explicit.
- **Installation.** `cmake --install` lays down the binary, the schemas, the
  documentation and a man page; `cpack` builds a `.deb` and a tarball. The man
  page is generated by the binary from the same key table that feeds `--help`
  and `?`, so it cannot document a binding that does not exist.

### Fixed

- Packaged builds no longer carry FTXUI's and utfcpp's headers, static
  libraries and cmake config files. Both are compiled into hextui, and utfcpp
  declares its install rules unconditionally, so hextui's own files now go in a
  named component and only that component is packaged.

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
