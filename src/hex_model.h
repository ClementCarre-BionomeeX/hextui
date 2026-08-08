#pragma once

#include "buffer.h"
#include "config.h"
#include "diff.h"
#include "digest_check.h"
#include "export.h"
#include "hash.h"
#include "helppages.h"
#include "history.h"
#include "inspect.h"
#include "ksy.h"
#include "lineedit.h"
#include "marks.h"
#include "minimap.h"
#include "picture.h"
#include "search.h"
#include "sidecar.h"
#include "structure.h"
#include "verify.h"

#include <ftxui/component/screen_interactive.hpp>
#include <memory>
#include <string>
#include <vector>

// Normal keys act on the file; the other two send every keystroke to the
// query or command line at the foot of the screen.
enum class InputMode { Normal, Search, Command };

// What the right-hand pane is showing. They compete for the same space, and
// showing one at a time beats splitting it three ways on an 80-column screen.
enum class SidePane { Inspector, Structure, Picture };

// Modal overlays. Only one can be up at a time, which is why this is one field
// rather than a bool apiece.
enum class Overlay { None, Help, Marks, Hashes, Verify };

struct HexModel {
  // Declared before `buffer`: Buffer's constructor starts the watcher thread,
  // whose callback dereferences `screen`, so `screen` must be bound first.
  ftxui::ScreenInteractive &screen;

  Buffer buffer;
  size_t viewport_size = 0;
  size_t viewport_offset = 0;
  size_t word_size = 4;
  size_t columns = 4;
  size_t move_count = 0;

  // TODO: change to a Command class
  std::string last_command = "";

  // View options.
  Overlay overlay = Overlay::None;

  // Which page of the help overlay is showing; `<` and `>` walk them. Kept
  // between openings, so `?` returns you to the page you were reading.
  //
  // How many pages there are depends on how tall the terminal is, so the view
  // works it out while drawing and leaves the count here for the controller
  // to wrap around.
  size_t help_page = 0;
  size_t help_page_count = 1;
  bool colour_bytes = true;
  bool show_entropy = false;
  Endianness endianness = Endianness::Little;
  NumberBase number_base = NumberBase::Decimal;

  // Set once at startup from the leading bytes; empty when unrecognised.
  std::string format_name;

  // What the title bar calls the file. Usually its path, but the bytes may
  // have come down a pipe, in which case the path is a temporary spool and
  // naming it would be misleading.
  std::string display_name;

  // Selection. `anchor` is where `v` was pressed; the cursor is the other end.
  bool selecting = false;
  size_t selection_anchor = 0;

  ExportFormat export_format = ExportFormat::Hex;

  // Search and the command line.
  InputMode mode = InputMode::Normal;
  LineEditor search_line;     // What is being typed after `/`.
  LineEditor command_line;    // What is being typed after `:`.
  SearchPattern pattern;      // The last query that was run.
  std::string status_message; // Transient feedback: misses, errors, exports.

  // What was typed at each prompt before. Search patterns persist into the
  // sidecar beside the file — the pattern that found something in this binary
  // last week is a finding, not just a keystroke. Commands do not: `:set
  // columns=8` says nothing about the file it was typed at.
  History search_history;
  History command_history;

  // Candidates from the last Tab, shown above the prompt when it was
  // ambiguous. Cleared by the next keystroke.
  std::vector<std::string> completions;

  // The prompt currently accepting keys, or nullptr in Normal mode.
  LineEditor *activeLine() {
    if (mode == InputMode::Search) return &search_line;
    if (mode == InputMode::Command) return &command_line;
    return nullptr;
  }

  // `z` is a prefix: zz, zt and zb all start with it. So are `m` and `'`,
  // which wait for the mark letter.
  bool pending_z = false;
  bool pending_mark = false;
  bool pending_jump = false;

  // Structure. Parsed once at startup: it follows lengths through the file,
  // which is a disk pass, not something to redo per frame.
  SidePane side_pane = SidePane::Inspector;
  Structure structure;

  // Kaitai schemas found in the search path, and the one in force. A built-in
  // parser wins when it recognises the file: it is the tested one. A schema
  // fills the gap when nothing built in matches, and `:ksy` overrides both.
  std::vector<KsySpec> ksy_specs;
  std::string ksy_in_use;

  // Checksums the file declares about itself, recomputed and compared.
  std::vector<ChecksumCheck> checksums;

  // Marks and the jump list. Marks and notes are written back to a sidecar
  // beside the file, so what you worked out survives quitting.
  Marks marks;
  JumpList jumps;
  std::vector<Note> notes;
  std::string sidecar_path;

  // The second file, when one has been given. Diffing is off until then.
  // The readers are built once, with it: rebuilding them per frame would mean
  // reopening both files on every keystroke.
  std::unique_ptr<Buffer> other;
  DiffFile diff_self;
  DiffFile diff_other;

  // The minimap, rebuilt only when the height or the file size changes: it
  // samples the whole file, so it is not free.
  bool show_minimap = false;
  std::vector<MinimapCell> minimap;
  size_t minimap_rows = 0;
  size_t minimap_file_size = 0;

  // The whole file as one picture, rebuilt only when the pane size or the
  // file size changes: it walks the file, so it is not free.
  Picture picture;
  size_t picture_side = 0;
  size_t picture_file_size = 0;

  // The hash overlay, computed on demand rather than per frame.
  bool show_hashes = false;
  Digests digests;
  std::string digest_scope;

  // The result of the last `:verify <digest>`, shown in the same overlay.
  // `ran` false means there has not been one.
  DigestCheck digest_check;

  // Read once at startup. Held so the view can reach the theme and so the
  // warnings can be shown after the screen exists.
  Config config;

  ftxui::Box content_box_;

  explicit HexModel(const std::string &filename,
                    ftxui::ScreenInteractive &screen);

  // Copies the settings that have a runtime equivalent into the model, so
  // `:set columns=8` and the config file end up in exactly the same fields.
  void applyConfig(const Config &loaded);

  size_t bytesPerRow() const { return columns * (word_size > 0 ? word_size : 1); }

  // Rows of data the screen can show, derived from the reflected box rather
  // than from `viewport_size`. The controller must not depend on a render
  // having already happened: on the very first keystroke it has not, and a
  // page scroll would otherwise move by nothing.
  size_t rowsPerScreen() const;

  // Inclusive byte range currently selected. Returns false when nothing is.
  bool selectionRange(size_t &begin, size_t &end) const;

  void adjustViewport();

  // Places `row` at the top, middle or bottom of the viewport.
  void scrollTo(size_t row_offset);

  // True once a second file has been opened to compare against.
  bool diffing() const { return other != nullptr; }

  // Opens `path` as the file to compare against. Returns false with a reason
  // in `error` if it cannot be read; the current comparison is left alone.
  bool openOther(const std::string &path, std::string &error);
  void closeOther();

  // Reparses the structure from the current file contents.
  void loadStructure();

  // Applies a specific .ksy file, overriding whatever is in force. Returns
  // false with a reason in `error`, leaving the current structure alone.
  bool applyKsyFile(const std::string &path, std::string &error);

  // Marks and notes, read once at startup and written back on every change.
  void loadNotes();
  bool saveNotes(std::string &error);

  // Recomputes every checksum the structure declares.
  void runVerify();
  const ChecksumCheck *checkAt(size_t offset) const;

  void addNote(size_t begin, size_t end, const std::string &text);
  bool removeNoteAt(size_t offset);
  const Note *noteAt(size_t offset) const { return note_at(notes, offset); }

  // Rebuilds the minimap if the height or the file size has moved since it was
  // last built. Cheap to call every frame; expensive only when it acts.
  void refreshMinimap(size_t rows);

  // The same, for the picture: rebuilt only when the side or the file size
  // changes. `side` is what the pane can fit, already a power of two.
  void refreshPicture(size_t side);
};
