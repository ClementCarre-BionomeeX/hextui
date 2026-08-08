#include "hex_controller.h"
#include "clipboard.h"
#include "complete.h"
#include "excmd.h"
#include "snapshot.h"

#include <ftxui/screen/terminal.hpp>

#include <algorithm>
#include <fstream>

using namespace ftxui;

HexController::HexController(HexModel &model) : model(model) {}

// --------------------------------------------------------------------------
// Jumps, marks and the jump list
// --------------------------------------------------------------------------

void HexController::jumpTo(size_t offset) {
  const size_t from = model.buffer.getAbsoluteCursor();
  if (from != offset) {
    model.jumps.push(from);
  }
  model.buffer.moveTo(offset);
}

bool HexController::processPendingMark(ftxui::Event const &event) {
  model.pending_mark = false;
  if (!event.is_character() || event.character().size() != 1) {
    return true; // Anything else cancels, as in vim.
  }

  const char letter = event.character()[0];
  const size_t cursor = model.buffer.getAbsoluteCursor();
  if (!model.marks.set(letter, cursor)) {
    model.status_message = "marks are a-z";
    return true;
  }
  std::string error;
  if (!model.saveNotes(error)) {
    model.status_message = std::string("mark ") + letter +
                           " set, but not saved: " + error;
    return true;
  }
  model.status_message =
      std::string("mark ") + letter + " set at " + std::to_string(cursor);
  model.last_command = std::string("m") + letter;
  return true;
}

bool HexController::processPendingJump(ftxui::Event const &event) {
  model.pending_jump = false;
  if (!event.is_character() || event.character().size() != 1) {
    return true;
  }

  const char letter = event.character()[0];

  // '' returns to where the last jump started, which is the top of the list.
  if (letter == '\'') {
    size_t target = 0;
    if (model.jumps.back(model.buffer.getAbsoluteCursor(), target)) {
      model.buffer.moveTo(target);
      model.status_message = "";
    } else {
      model.status_message = "no previous position";
    }
    model.last_command = "''";
    return true;
  }

  size_t target = 0;
  if (!model.marks.get(letter, target)) {
    model.status_message = std::string("mark not set: ") + letter;
    return true;
  }
  if (target >= model.buffer.fileSize()) {
    model.status_message =
        std::string("mark ") + letter + " is past the end of the file";
    return true;
  }

  jumpTo(target);
  model.status_message = "";
  model.last_command = std::string("'") + letter;
  return true;
}

// --------------------------------------------------------------------------
// Structure and diff navigation
// --------------------------------------------------------------------------

void HexController::moveToField(bool forward) {
  if (model.structure.empty()) {
    model.status_message = "no structure parsed for this file";
    return;
  }

  const size_t cursor = model.buffer.getAbsoluteCursor();
  size_t target = 0;
  const bool found = forward
                         ? next_field_start(model.structure, cursor, target)
                         : previous_field_start(model.structure, cursor, target);
  if (!found) {
    model.status_message = forward ? "last field" : "first field";
    return;
  }

  model.buffer.moveTo(target);
  const Field *field = field_at(model.structure, target);
  model.status_message = field != nullptr ? field->name : "";
}

void HexController::moveToDifference(bool forward) {
  if (!model.diffing()) {
    model.status_message = "no file to compare against (:diff <file>)";
    return;
  }

  const size_t cursor = model.buffer.getAbsoluteCursor();
  size_t target = 0;
  const bool found =
      forward ? next_difference(model.diff_self, model.diff_other, cursor + 1,
                                target)
              : previous_difference(model.diff_self, model.diff_other, cursor,
                                    target);
  if (!found) {
    model.status_message = forward ? "no later difference"
                                   : "no earlier difference";
    return;
  }

  // A difference past the end of this file cannot be shown; say so rather
  // than moving the cursor somewhere that does not exist.
  if (target >= model.buffer.fileSize()) {
    model.status_message = "the files differ past the end of this one, at " +
                           std::to_string(target);
    return;
  }

  jumpTo(target);
  model.status_message = "";
}

void HexController::computeHashes() {
  // A verdict from an earlier `:verify` is about digests that are about to be
  // replaced. Leaving it on screen beside new numbers would be a lie -- in
  // one direction "this file is fine", in the other "this file is not" -- so
  // both the overlay's copy and the status bar's go.
  model.digest_check = DigestCheck{};
  model.status_message = "";

  size_t begin = 0, end = 0;
  if (model.selectionRange(begin, end)) {
    model.digests = hash_range(model.buffer.blockReader(), begin,
                               end - begin + 1);
    model.digest_scope = "selection at " + std::to_string(begin);
  } else {
    model.digests =
        hash_range(model.buffer.blockReader(), 0, model.buffer.fileSize());
    model.digest_scope = "whole file";
  }
  model.overlay = Overlay::Hashes;
}

// --------------------------------------------------------------------------
// Search
// --------------------------------------------------------------------------

void HexController::runSearch(bool forward, size_t repeat) {
  if (!model.pattern.valid()) {
    model.status_message = "no previous search";
    return;
  }

  size_t cursor = model.buffer.getAbsoluteCursor();
  bool found = false;

  for (size_t i = 0; i < repeat; ++i) {
    size_t hit = 0;
    const bool ok = forward ? model.buffer.findNext(cursor, model.pattern, hit)
                            : model.buffer.findPrev(cursor, model.pattern, hit);
    if (!ok) {
      found = false;
      break;
    }
    cursor = hit;
    found = true;
  }

  if (found) {
    jumpTo(cursor);
    model.status_message = "";
  } else {
    model.status_message = "not found: " + model.pattern.display;
  }
}

bool HexController::editPrompt(LineEditor &line, History &history,
                               ftxui::Event const &event) {
  // Motion. None of these change the text, so history browsing survives them:
  // moving the caret through a recalled command is the point of recalling it.
  if (event == Event::ArrowLeft) {
    line.left();
    return true;
  }
  if (event == Event::ArrowRight) {
    line.right();
    return true;
  }
  if (event == Event::ArrowLeftCtrl) {
    line.wordLeft();
    return true;
  }
  if (event == Event::ArrowRightCtrl) {
    line.wordRight();
    return true;
  }
  if (event == Event::Home || event == Event::CtrlA) {
    line.home();
    return true;
  }
  if (event == Event::End || event == Event::CtrlE) {
    line.end();
    return true;
  }

  // History. Up from an untouched prompt gives the newest entry; Down past the
  // newest gives back whatever was half-typed when browsing started.
  if (event == Event::ArrowUp) {
    std::string recalled;
    if (history.previous(line.text(), recalled)) {
      line.set(recalled);
    }
    model.completions.clear();
    return true;
  }
  if (event == Event::ArrowDown) {
    std::string recalled;
    if (history.next(recalled)) {
      line.set(recalled);
    }
    model.completions.clear();
    return true;
  }

  // Deletion. Editing the text abandons the history position: what is in the
  // prompt is no longer the entry we recalled.
  if (event == Event::Delete) {
    line.erase();
    history.stopBrowsing();
    model.completions.clear();
    return true;
  }
  if (event == Event::CtrlW) {
    line.deleteWordBefore();
    history.stopBrowsing();
    model.completions.clear();
    return true;
  }
  if (event == Event::CtrlK) {
    line.killToEnd();
    history.stopBrowsing();
    model.completions.clear();
    return true;
  }
  if (event == Event::CtrlU) {
    line.killToStart();
    history.stopBrowsing();
    model.completions.clear();
    return true;
  }

  return false;
}

bool HexController::processSearchInput(ftxui::Event const &event) {
  if (event == Event::Escape) {
    model.mode = InputMode::Normal;
    model.search_line.clear();
    model.search_history.stopBrowsing();
    model.completions.clear();
    model.status_message = "";
    return true;
  }

  if (event == Event::Return) {
    const std::string typed = model.search_line.text();
    const SearchPattern parsed = parse_pattern(typed);
    model.mode = InputMode::Normal;
    model.completions.clear();

    if (!parsed.valid()) {
      // Keep the previous pattern: a typo should not disable n/N.
      model.status_message = "bad pattern: " + parsed.error;
      model.search_line.clear();
      model.search_history.stopBrowsing();
      return true;
    }

    // Remember what was typed, not how it was parsed: recalling `"PNG"` should
    // give back the quotes you would have to retype.
    model.search_history.add(typed);
    // Best effort: the pattern is worth keeping, not worth interrupting a
    // search to complain about.
    std::string save_error;
    model.saveNotes(save_error);

    model.pattern = parsed;
    model.search_line.clear();
    model.last_command = "/" + parsed.display;

    // Start from one before the cursor so a match *at* the cursor is found.
    const size_t cursor = model.buffer.getAbsoluteCursor();
    size_t hit = 0;
    const size_t from = cursor > 0 ? cursor - 1 : model.buffer.fileSize();
    if (model.buffer.findNext(from, model.pattern, hit)) {
      jumpTo(hit);
      model.status_message = "";
    } else {
      model.status_message = "not found: " + model.pattern.display;
    }
    return true;
  }

  if (event == Event::Backspace) {
    // Backspace at an empty prompt closes it, as `/` then immediately undoing
    // it should not leave you stuck in search mode.
    if (!model.search_line.backspace()) {
      model.mode = InputMode::Normal;
      model.status_message = "";
    }
    model.search_history.stopBrowsing();
    return true;
  }

  if (editPrompt(model.search_line, model.search_history, event)) {
    return true;
  }

  if (event.is_character()) {
    model.search_line.insert(event.character());
    model.search_history.stopBrowsing();
    model.completions.clear();
    return true;
  }

  return true; // Swallow everything else while the query line is open.
}

// --------------------------------------------------------------------------
// Selection and export
// --------------------------------------------------------------------------

std::vector<uint8_t> HexController::currentBytes() const {
  size_t begin = 0, end = 0;
  if (!model.selectionRange(begin, end)) {
    begin = model.buffer.getAbsoluteCursor();
    end = begin;
  }
  return model.buffer.readRange(begin, end - begin + 1);
}

void HexController::yankSelection() {
  const std::vector<uint8_t> bytes = currentBytes();
  if (bytes.empty()) {
    model.status_message = "nothing to copy";
    return;
  }

  const std::string payload = format_bytes(bytes, model.export_format);
  std::string error;
  if (copy_to_clipboard(payload, error)) {
    model.status_message = "copied " + std::to_string(bytes.size()) +
                           " bytes as " +
                           export_format_name(model.export_format);
    model.selecting = false;
  } else {
    model.status_message = error;
  }
}

void HexController::writeSelection(const std::string &path) {
  const std::vector<uint8_t> bytes = currentBytes();
  if (bytes.empty()) {
    model.status_message = "nothing to write";
    return;
  }

  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    model.status_message = "cannot open " + path;
    return;
  }
  out.write(reinterpret_cast<const char *>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
  if (!out) {
    model.status_message = "write failed: " + path;
    return;
  }

  model.status_message =
      "wrote " + std::to_string(bytes.size()) + " bytes to " + path;
  model.selecting = false;
}

void HexController::verifyAgainstDigest(const std::string &argument) {
  // Split off the first word: it may be an algorithm name, or `sums`, or the
  // digest itself.
  std::string first = argument;
  std::string rest;
  const size_t space = argument.find_first_of(" \t");
  if (space != std::string::npos) {
    first = argument.substr(0, space);
    rest = argument.substr(space + 1);
    while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) {
      rest.erase(0, 1);
    }
  }

  std::string expected;
  std::string source;
  DigestAlgorithm algorithm = DigestAlgorithm::Sha256;

  const std::string lowered = [&first] {
    std::string out = first;
    for (char &c : out) {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
  }();

  if (lowered == "sums" || lowered == "sum" || lowered == "manifest") {
    if (rest.empty()) {
      model.status_message = "verify sums needs a manifest file";
      return;
    }
    std::ifstream file(rest);
    if (!file) {
      model.status_message = "cannot read " + rest;
      return;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();

    const std::vector<ManifestEntry> entries = parse_manifest(buffer.str());
    if (entries.empty()) {
      model.status_message = rest + " holds no checksum lines";
      return;
    }

    // Match on the name hextui was given, not on the spool a pipe was
    // written to -- the manifest lists the file, not our temporary copy.
    const std::string subject =
        model.display_name.empty() ? model.buffer.filename()
                                   : model.display_name;
    const ManifestEntry *entry = manifest_entry_for(entries, subject);
    if (entry == nullptr) {
      model.status_message = "no entry for " +
                             std::filesystem::path(subject).filename().string() +
                             " in " + rest;
      return;
    }
    if (!digest_algorithm_for_length(entry->digest.size(), algorithm)) {
      model.status_message = "unrecognised digest length in " + rest;
      return;
    }
    expected = entry->digest;
    source = std::filesystem::path(rest).filename().string();
  } else if (parse_digest_algorithm(first, algorithm)) {
    if (rest.empty()) {
      model.status_message = std::string("verify ") +
                             digest_algorithm_name(algorithm) +
                             " needs a digest to compare against";
      return;
    }
    expected = normalise_digest(rest);
  } else {
    // No algorithm given: the length says which it is.
    expected = normalise_digest(argument);
    if (expected.empty()) {
      model.status_message = "not a digest, an algorithm or `sums <file>`";
      return;
    }
    if (!digest_algorithm_for_length(expected.size(), algorithm)) {
      model.status_message =
          "a digest of " + std::to_string(expected.size()) +
          " characters matches no algorithm hextui computes";
      return;
    }
  }

  // Always the whole file: a published digest is about the file, and
  // silently checking a selection against it would be a trap.
  const size_t size = model.buffer.fileSize();
  const Digests digests = hash_range(model.buffer.blockReader(), 0, size);
  const DigestCheck check = compare_digest(
      algorithm, expected, digest_from(digests, algorithm), source);

  // Show the digests too, so a mismatch can be read rather than retyped.
  model.digests = digests;
  model.digest_scope = "whole file, " + std::to_string(size) + " bytes";
  model.overlay = Overlay::Hashes;
  model.digest_check = check;

  model.status_message = digest_check_summary(check);
}

void HexController::writeSnapshot(const std::string &path) {
  if (!frame_source_) {
    model.status_message = "nothing to export from"; // No view attached.
    return;
  }

  // Render into a screen of our own rather than reading the live one: the
  // status line is about to say "wrote ...", and a snapshot showing that
  // message would be a picture of the export rather than of the file.
  const int width = model.screen.dimx();
  const int height = model.screen.dimy();
  if (width <= 0 || height <= 0) {
    model.status_message = "the screen has no size yet";
    return;
  }

  ftxui::Screen screen = ftxui::Screen::Create(ftxui::Dimension::Fixed(width),
                                               ftxui::Dimension::Fixed(height));

  // FTXUI reduces a colour to what the terminal supports *in the Color
  // constructor*, so on a 16-colour terminal `Color::RGB(0x12, 0x34, 0x56)`
  // has already become the nearest palette entry before anything can read it
  // back. An HTML or SVG file has no such limit, and a report of a screen
  // flattened to sixteen colours would be a worse record than the one the
  // person exporting it was looking at.
  //
  // The colours are built inside frame_source_(), so asserting full support
  // across that call -- and only that call -- is what captures them intact.
  const ftxui::Terminal::Color support = ftxui::Terminal::ColorSupport();
  ftxui::Terminal::SetColorSupport(ftxui::Terminal::Color::TrueColor);
  ftxui::Element frame = frame_source_();
  ftxui::Render(screen, frame);
  ftxui::Terminal::SetColorSupport(support);

  const SnapshotFormat format = snapshot_format_for(path);
  const std::string title =
      (model.display_name.empty() ? model.buffer.filename()
                                  : model.display_name) +
      " - hextui";

  std::ofstream out(path, std::ios::trunc);
  if (!out) {
    model.status_message = "cannot open " + path;
    return;
  }
  out << snapshot(screen, format, title);
  if (!out) {
    model.status_message = "write failed: " + path;
    return;
  }

  model.status_message = std::string("wrote the screen as ") +
                         snapshot_format_name(format) + " to " + path;
}

// --------------------------------------------------------------------------
// The `:` command line
// --------------------------------------------------------------------------

void HexController::runExCommand(const std::string &line) {
  const ExCommand cmd = parse_ex(line);

  switch (cmd.kind) {
  case ExKind::Error:
    model.status_message = cmd.error;
    return;

  case ExKind::Quit:
    model.screen.ExitLoopClosure()();
    return;

  case ExKind::Help:
    model.overlay = Overlay::Help;
    return;

  case ExKind::Goto: {
    const size_t size = model.buffer.fileSize();
    if (size == 0) {
      model.status_message = "empty file";
      return;
    }
    if (cmd.offset >= size) {
      model.status_message = "offset past end of file";
      return;
    }
    jumpTo(cmd.offset);
    model.status_message = "";
    return;
  }

  case ExKind::GotoEnd: {
    const size_t size = model.buffer.fileSize();
    if (size > 0) {
      jumpTo(size - 1);
    }
    model.status_message = "";
    return;
  }

  case ExKind::Diff: {
    if (cmd.argument.empty()) {
      if (!model.diffing()) {
        model.status_message = "diff needs a file name";
        return;
      }
      model.closeOther();
      model.status_message = "comparison closed";
      return;
    }
    std::string error;
    if (!model.openOther(cmd.argument, error)) {
      model.status_message = error;
      return;
    }
    size_t first = 0;
    if (next_difference(model.diff_self, model.diff_other, 0, first)) {
      model.status_message = "first difference at " + std::to_string(first);
    } else {
      model.status_message = "the files are identical";
    }
    return;
  }

  case ExKind::Hash:
    computeHashes();
    return;

  case ExKind::Marks:
    model.overlay = Overlay::Marks;
    return;

  case ExKind::Note: {
    size_t begin = 0, end = 0;
    if (!model.selectionRange(begin, end)) {
      begin = model.buffer.getAbsoluteCursor();
      end = begin;
    }
    model.addNote(begin, end, cmd.argument);
    model.selecting = false;

    std::string error;
    if (!model.saveNotes(error)) {
      // The note is in memory either way; say plainly that it will not last.
      model.status_message = "note added, but not saved: " + error;
      return;
    }
    model.status_message = "noted " + std::to_string(end - begin + 1) +
                           " bytes at " + std::to_string(begin);
    return;
  }

  case ExKind::DelNote: {
    if (!model.removeNoteAt(model.buffer.getAbsoluteCursor())) {
      model.status_message = "no note here";
      return;
    }
    std::string error;
    if (!model.saveNotes(error)) {
      model.status_message = "note removed, but not saved: " + error;
      return;
    }
    model.status_message = "note removed";
    return;
  }

  case ExKind::Verify: {
    if (!cmd.argument.empty()) {
      verifyAgainstDigest(cmd.argument);
      return;
    }
    model.runVerify();
    model.overlay = Overlay::Verify;
    model.status_message = checksum_summary(model.checksums);
    return;
  }

  case ExKind::Ksy: {
    std::string error;
    if (!model.applyKsyFile(cmd.argument, error)) {
      model.status_message = error;
      return;
    }
    model.side_pane = SidePane::Structure;
    model.status_message = "applied " + cmd.argument + ": " +
                           std::to_string(model.structure.fields.size()) +
                           " fields";
    return;
  }

  case ExKind::Write:
    writeSelection(cmd.argument);
    return;

  case ExKind::Snapshot:
    writeSnapshot(cmd.argument);
    return;

  case ExKind::Copy: {
    if (!cmd.argument.empty()) {
      ExportFormat format = model.export_format;
      if (!parse_export_format(cmd.argument, format)) {
        model.status_message = "unknown format: " + cmd.argument +
                               " (hex, c, python, base64)";
        return;
      }
      model.export_format = format;
    }
    yankSelection();
    return;
  }

  case ExKind::Set: {
    long value = 0;
    try {
      value = std::stol(cmd.value);
    } catch (const std::exception &) {
      model.status_message = "not a number: " + cmd.value;
      return;
    }
    if (value < 1) {
      model.status_message = cmd.name + " must be at least 1";
      return;
    }

    if (cmd.name == "columns" || cmd.name == "cols") {
      model.columns = static_cast<size_t>(value);
    } else if (cmd.name == "words" || cmd.name == "wordsize") {
      model.word_size = static_cast<size_t>(value);
    } else {
      model.status_message = "unknown option: " + cmd.name;
      return;
    }
    model.status_message = "";
    return;
  }
  }
}

void HexController::completeCommand() {
  const Completion completion =
      complete_command(model.command_line.text(), model.command_line.caret());

  model.completions.clear();
  if (completion.empty()) {
    return;
  }

  // Insert as far as every candidate agrees. With one match that is the whole
  // word; with several it advances to the ambiguity and stops, which is where
  // the next keystroke has to disambiguate anyway.
  const std::string current =
      model.command_line.text().substr(completion.begin,
                                       completion.end - completion.begin);
  if (completion.insertion.size() > current.size()) {
    std::string line = model.command_line.text();
    line.replace(completion.begin, completion.end - completion.begin,
                 completion.insertion);
    model.command_line.set(line);
    model.command_line.setCaret(completion.begin + completion.insertion.size());
  }

  // A single directory is not finished — a second Tab descends into it — so
  // it stays on the list rather than looking complete.
  if (completion.ambiguous()) {
    model.completions = completion.matches;
  }
}

bool HexController::processCommandInput(ftxui::Event const &event) {
  if (event == Event::Escape) {
    model.mode = InputMode::Normal;
    model.command_line.clear();
    model.command_history.stopBrowsing();
    model.completions.clear();
    model.status_message = "";
    return true;
  }

  if (event == Event::Return) {
    const std::string line = model.command_line.text();
    model.mode = InputMode::Normal;
    model.command_line.clear();
    model.completions.clear();
    model.command_history.add(line);
    model.last_command = ":" + line;
    runExCommand(line);
    return true;
  }

  if (event == Event::Tab) {
    completeCommand();
    model.command_history.stopBrowsing();
    return true;
  }

  if (event == Event::Backspace) {
    if (!model.command_line.backspace()) {
      model.mode = InputMode::Normal;
      model.status_message = "";
    }
    model.command_history.stopBrowsing();
    model.completions.clear();
    return true;
  }

  if (editPrompt(model.command_line, model.command_history, event)) {
    return true;
  }

  if (event.is_character()) {
    model.command_line.insert(event.character());
    model.command_history.stopBrowsing();
    model.completions.clear();
    return true;
  }

  return true;
}

// --------------------------------------------------------------------------
// Viewport placement
// --------------------------------------------------------------------------

void HexController::placeCursorRow(char where) {
  const size_t bytes_per_row = model.bytesPerRow();
  if (bytes_per_row == 0) {
    return;
  }

  const size_t cursor_row = model.buffer.getAbsoluteCursor() / bytes_per_row;
  size_t top_row = cursor_row;

  if (where == 'z') {
    const size_t half = model.rowsPerScreen() / 2;
    top_row = (cursor_row > half) ? cursor_row - half : 0;
  } else if (where == 'b') {
    const size_t rows = model.rowsPerScreen();
    const size_t span = rows > 0 ? rows - 1 : 0;
    top_row = (cursor_row > span) ? cursor_row - span : 0;
  }

  model.scrollTo(top_row * bytes_per_row);
}

void HexController::scrollRows(bool down, size_t rows) {
  // Never scroll by nothing: if the viewport has not been measured yet, one
  // row is a far better answer than standing still.
  const size_t bytes = std::max<size_t>(rows, 1) * model.bytesPerRow();
  if (down) {
    model.buffer.moveRight(bytes);
  } else {
    model.buffer.moveLeft(bytes);
  }
}

// --------------------------------------------------------------------------
// Dispatch
// --------------------------------------------------------------------------

bool HexController::processEvent(ftxui::Event const &event) {
  bool updated = false;

  if (event == Event::Custom) {
    return true;
  }

  // The view posts this from its very first frame, before the layout is known
  // and therefore before the viewport size exists. Claiming the event forces
  // the immediate redraw that computes it -- otherwise the first keystroke is
  // handled against a viewport of zero and scrolls nowhere.
  if (event == Event::Special("Loading")) {
    return true;
  }

  // Overlays are modal: they consume every key until dismissed.
  if (model.overlay != Overlay::None) {
    // The help overlay has pages. Arrows as well as `<` and `>`, because the
    // angle brackets are shifted on every layout and one of these is easier
    // to reach than the other depending on which layout you have.
    if (model.overlay == Overlay::Help && model.help_page_count > 0) {
      const size_t count = model.help_page_count;
      if (event == Event::Character('>') || event == Event::ArrowRight ||
          event == Event::Tab) {
        model.help_page = (model.help_page + 1) % count;
        return true;
      }
      if (event == Event::Character('<') || event == Event::ArrowLeft) {
        model.help_page = (model.help_page + count - 1) % count;
        return true;
      }
    }

    if (event == Event::Character('?') || event == Event::Escape ||
        event == Event::Character('q') || event == Event::Return ||
        event == Event::Character('#') || event == Event::Character('H')) {
      model.overlay = Overlay::None;
    }
    return true;
  }

  if (model.mode == InputMode::Search) {
    return processSearchInput(event);
  }
  if (model.mode == InputMode::Command) {
    return processCommandInput(event);
  }

  // `z` waits for the second key of zz / zt / zb.
  if (model.pending_z) {
    model.pending_z = false;
    if (event == Event::Character('z') || event == Event::Character('t') ||
        event == Event::Character('b')) {
      placeCursorRow(event.character()[0]);
      model.last_command = std::string("z") + event.character()[0];
      return true;
    }
    return true; // Any other key cancels the prefix.
  }

  // `m` and `'` are prefixes too: both wait for a mark letter.
  if (model.pending_mark) {
    return processPendingMark(event);
  }
  if (model.pending_jump) {
    return processPendingJump(event);
  }

  // Handle number prefix (0-9), vim style: it multiplies the next command.
  if (event.is_character() && event.character().size() == 1 &&
      event.character()[0] >= '0' && event.character()[0] <= '9') {
    model.move_count = model.move_count * 10 + (event.character()[0] - '0');
    model.last_command = "";
    return true;
  }

  // Default move amount (1 if no prefix was set). The count is *not* cleared
  // here: an event this function does not recognise -- a resize, a refresh,
  // the watcher firing -- would otherwise silently discard a half-typed
  // prefix. It is cleared at the bottom, only once something consumed it.
  const size_t count = model.move_count;
  const size_t amount = (count > 0) ? count : 1;

  const std::string prefix = (amount > 1 ? std::to_string(amount) : "");
  const size_t word_size = model.word_size > 0 ? model.word_size : 1;
  const size_t bytes_per_row = model.columns * word_size;

  // Movement commands
  if (event == Event::Character('h') || event == Event::ArrowLeft) {
    model.buffer.moveLeft(amount);
    model.last_command = prefix + "h";
    updated = true;
  }
  if (event == Event::Character('l') || event == Event::ArrowRight) {
    model.buffer.moveRight(amount);
    model.last_command = prefix + "l";
    updated = true;
  }
  if (event == Event::Character('k') || event == Event::ArrowUp) {
    model.buffer.moveLeft(amount * bytes_per_row);
    model.last_command = prefix + "k";
    updated = true;
  }
  if (event == Event::Character('j') || event == Event::ArrowDown) {
    model.buffer.moveRight(amount * bytes_per_row);
    model.last_command = prefix + "j";
    updated = true;
  }

  // 'w': move forward to the start of the next word.
  // The cursor is re-read each iteration; using a value captured before the
  // loop would repeat the same (mis-aligned) distance `amount` times.
  if (event == Event::Character('w')) {
    for (size_t i = 0; i < amount; ++i) {
      const size_t cursor = model.buffer.getAbsoluteCursor();
      model.buffer.moveRight(word_size - (cursor % word_size));
    }
    model.last_command = prefix + "w";
    updated = true;
  }

  // 'b': move backward to the start of the previous word.
  if (event == Event::Character('b')) {
    for (size_t i = 0; i < amount; ++i) {
      const size_t cursor = model.buffer.getAbsoluteCursor();
      if (cursor == 0) {
        break;
      }
      const size_t offset = cursor % word_size;
      model.buffer.moveLeft(offset == 0 ? word_size : offset);
    }
    model.last_command = prefix + "b";
    updated = true;
  }

  // 'e': move to the end of the current word, or of the next one if the
  // cursor already sits on a word end.
  if (event == Event::Character('e')) {
    for (size_t i = 0; i < amount; ++i) {
      const size_t cursor = model.buffer.getAbsoluteCursor();
      const size_t offset = cursor % word_size;
      const size_t to_word_end = word_size - 1 - offset;
      model.buffer.moveRight(to_word_end == 0 ? word_size : to_word_end);
    }
    model.last_command = prefix + "e";
    updated = true;
  }

  // 'g' goes to the start; a count makes it an absolute offset, as does 'G'
  // with a count -- 500G is the vim way of saying "go to 500".
  if (event == Event::Character('g')) {
    if (count > 0) {
      jumpTo(count);
      model.last_command = prefix + "g";
    } else {
      jumpTo(0);
      model.last_command = "g";
    }
    updated = true;
  }
  if (event == Event::Character('G')) {
    if (count > 0) {
      jumpTo(count);
      model.last_command = prefix + "G";
    } else {
      const size_t size = model.buffer.fileSize();
      jumpTo(size > 0 ? size - 1 : 0);
      model.last_command = "G";
    }
    updated = true;
  }

  if (event == Event::Character('z')) {
    model.pending_z = true;
    return true;
  }

  // Page and half-page scrolls.
  if (event == Event::CtrlD) {
    scrollRows(true, model.rowsPerScreen() / 2);
    model.last_command = "^D";
    updated = true;
  }
  if (event == Event::CtrlU) {
    scrollRows(false, model.rowsPerScreen() / 2);
    model.last_command = "^U";
    updated = true;
  }
  if (event == Event::CtrlF || event == Event::PageDown) {
    scrollRows(true, model.rowsPerScreen());
    model.last_command = "^F";
    updated = true;
  }
  if (event == Event::CtrlB || event == Event::PageUp) {
    scrollRows(false, model.rowsPerScreen());
    model.last_command = "^B";
    updated = true;
  }

  // Event::Home/End cover the common terminals; the raw sequences are kept
  // for the ones that report the legacy CSI forms.
  const auto legacy_home = Event::Special({27, 91, 72});
  if (event == Event::Home || event == legacy_home) {
    model.buffer.goHome();
    model.last_command = "Home";
    updated = true;
  }

  const auto legacy_end = Event::Special({27, 91, 70});
  if (event == Event::End || event == legacy_end) {
    model.buffer.goEnd();
    model.last_command = "End";
    updated = true;
  }

  // Search and the command line.
  if (event == Event::Character('/')) {
    model.mode = InputMode::Search;
    model.search_line.clear();
    model.search_history.stopBrowsing();
    model.completions.clear();
    model.status_message = "";
    model.move_count = 0;
    return true;
  }
  if (event == Event::Character(':')) {
    model.mode = InputMode::Command;
    model.command_line.clear();
    model.command_history.stopBrowsing();
    model.completions.clear();
    model.status_message = "";
    model.move_count = 0;
    return true;
  }
  if (event == Event::Character('n')) {
    runSearch(/*forward=*/true, amount);
    model.last_command = prefix + "n";
    updated = true;
  }
  if (event == Event::Character('N')) {
    runSearch(/*forward=*/false, amount);
    model.last_command = prefix + "N";
    updated = true;
  }

  // Selection.
  if (event == Event::Character('v')) {
    model.selecting = !model.selecting;
    model.selection_anchor = model.buffer.getAbsoluteCursor();
    model.last_command = "v";
    model.status_message = model.selecting ? "" : "selection cleared";
    updated = true;
  }
  if (event == Event::Character('y')) {
    yankSelection();
    model.last_command = "y";
    updated = true;
  }
  if (event == Event::Character('Y')) {
    model.export_format = next_export_format(model.export_format);
    model.status_message =
        std::string("copy format: ") + export_format_name(model.export_format);
    model.last_command = "Y";
    updated = true;
  }

  const auto alt_minus = Event::Special({27, 45});
  if (event == alt_minus) { // Alt+"-": shrink the word size
    model.word_size = (model.word_size > amount) ? model.word_size - amount : 1;
    model.last_command = prefix + "Alt -";
    updated = true;
  }

  if (event == Event::Character('-')) { // "-": remove columns
    model.columns = (model.columns > amount) ? model.columns - amount : 1;
    model.last_command = prefix + "-";
    updated = true;
  }

  const auto alt_plus = Event::Special({27, 43});
  if (event == alt_plus) { // Alt+"+": grow the word size
    model.word_size += amount;
    model.last_command = prefix + "Alt +";
    updated = true;
  }

  if (event == Event::Character('+')) { // "+": add columns
    model.columns += amount;
    model.last_command = prefix + "+";
    updated = true;
  }

  if (event == Event::Character('c')) {
    model.colour_bytes = !model.colour_bytes;
    model.last_command = "c";
    updated = true;
  }

  if (event == Event::Character('%')) {
    model.show_entropy = !model.show_entropy;
    model.last_command = "%";
    updated = true;
  }

  if (event == Event::Character('E')) {
    model.endianness = (model.endianness == Endianness::Little)
                           ? Endianness::Big
                           : Endianness::Little;
    model.last_command = "E";
    updated = true;
  }

  if (event == Event::Character('B')) {
    model.number_base = next_number_base(model.number_base);
    model.last_command = "B";
    updated = true;
  }

  // Marks and the jump list.
  if (event == Event::Character('m')) {
    model.pending_mark = true;
    return true;
  }
  if (event == Event::Character('\'') || event == Event::Character('`')) {
    model.pending_jump = true;
    return true;
  }
  if (event == Event::CtrlO) {
    size_t target = 0;
    if (model.jumps.back(model.buffer.getAbsoluteCursor(), target)) {
      model.buffer.moveTo(target);
      model.status_message = "";
    } else {
      model.status_message = "start of the jump list";
    }
    model.last_command = "^O";
    updated = true;
  }
  if (event == Event::Tab) {
    size_t target = 0;
    if (model.jumps.forward(target)) {
      model.buffer.moveTo(target);
      model.status_message = "";
    } else {
      model.status_message = "end of the jump list";
    }
    model.last_command = "Tab";
    updated = true;
  }

  // Structure.
  if (event == Event::Character('s')) {
    model.side_pane = (model.side_pane == SidePane::Structure)
                          ? SidePane::Inspector
                          : SidePane::Structure;
    model.last_command = "s";
    updated = true;
  }
  // The whole file as one picture, in the same pane.
  if (event == Event::Character('P')) {
    model.side_pane = (model.side_pane == SidePane::Picture)
                          ? SidePane::Inspector
                          : SidePane::Picture;
    model.last_command = "P";
    updated = true;
  }
  // Three spellings of the same two motions. `[` and `]` are the vim-shaped
  // ones but sit behind AltGr on a French layout, and stepping through fields
  // is something you do repeatedly; `f`/`F` need no modifier anywhere, and
  // `(`/`)` are unshifted on AZERTY.
  if (event == Event::Character(']') || event == Event::Character('f') ||
      event == Event::Character(')')) {
    moveToField(/*forward=*/true);
    model.last_command = event.character();
    updated = true;
  }
  if (event == Event::Character('[') || event == Event::Character('F') ||
      event == Event::Character('(')) {
    moveToField(/*forward=*/false);
    model.last_command = event.character();
    updated = true;
  }

  // Diff.
  if (event == Event::Character('d')) {
    moveToDifference(/*forward=*/true);
    model.last_command = "d";
    updated = true;
  }
  if (event == Event::Character('D')) {
    moveToDifference(/*forward=*/false);
    model.last_command = "D";
    updated = true;
  }

  // The minimap and the digests.
  if (event == Event::Character('M')) {
    model.show_minimap = !model.show_minimap;
    model.last_command = "M";
    updated = true;
  }
  // `#` is AltGr+3 on a French layout, so `H` does the same thing.
  if (event == Event::Character('#') || event == Event::Character('H')) {
    computeHashes();
    model.last_command = event.character();
    return true;
  }

  if (event == Event::Character('?')) {
    model.overlay = Overlay::Help;
    return true;
  }

  if (event == Event::Character('r')) {
    model.buffer.reload();
    model.loadStructure();
    // The contents may have changed without the size changing, which is
    // exactly the case the minimap's cache key cannot see.
    model.minimap.clear();
    model.last_command = "r";
    updated = true;
  }

  if (event == Event::Character('q')) {
    model.screen.ExitLoopClosure()();
    return true;
  }

  if (updated) {
    model.move_count = 0; // Consumed.
  }
  return updated;
}
