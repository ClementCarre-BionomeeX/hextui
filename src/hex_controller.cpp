#include "hex_controller.h"
#include "clipboard.h"
#include "excmd.h"

#include <algorithm>
#include <fstream>

using namespace ftxui;

HexController::HexController(HexModel &model) : model(model) {}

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
    model.buffer.moveTo(cursor);
    model.status_message = "";
  } else {
    model.status_message = "not found: " + model.pattern.display;
  }
}

bool HexController::processSearchInput(ftxui::Event const &event) {
  if (event == Event::Escape) {
    model.mode = InputMode::Normal;
    model.search_input.clear();
    model.status_message = "";
    return true;
  }

  if (event == Event::Return) {
    const SearchPattern parsed = parse_pattern(model.search_input);
    model.mode = InputMode::Normal;

    if (!parsed.valid()) {
      // Keep the previous pattern: a typo should not disable n/N.
      model.status_message = "bad pattern: " + parsed.error;
      model.search_input.clear();
      return true;
    }

    model.pattern = parsed;
    model.search_input.clear();
    model.last_command = "/" + parsed.display;

    // Start from one before the cursor so a match *at* the cursor is found.
    const size_t cursor = model.buffer.getAbsoluteCursor();
    size_t hit = 0;
    const size_t from = cursor > 0 ? cursor - 1 : model.buffer.fileSize();
    if (model.buffer.findNext(from, model.pattern, hit)) {
      model.buffer.moveTo(hit);
      model.status_message = "";
    } else {
      model.status_message = "not found: " + model.pattern.display;
    }
    return true;
  }

  if (event == Event::Backspace) {
    // Drop a whole UTF-8 code point, not a single byte.
    while (!model.search_input.empty() &&
           (static_cast<unsigned char>(model.search_input.back()) & 0xC0) ==
               0x80) {
      model.search_input.pop_back();
    }
    if (!model.search_input.empty()) {
      model.search_input.pop_back();
    }
    return true;
  }

  if (event.is_character()) {
    model.search_input += event.character();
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
    model.show_help = true;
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
    model.buffer.moveTo(cmd.offset);
    model.status_message = "";
    return;
  }

  case ExKind::GotoEnd:
    model.buffer.goEnd();
    model.status_message = "";
    return;

  case ExKind::Write:
    writeSelection(cmd.argument);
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

bool HexController::processCommandInput(ftxui::Event const &event) {
  if (event == Event::Escape) {
    model.mode = InputMode::Normal;
    model.command_input.clear();
    model.status_message = "";
    return true;
  }

  if (event == Event::Return) {
    const std::string line = model.command_input;
    model.mode = InputMode::Normal;
    model.command_input.clear();
    model.last_command = ":" + line;
    runExCommand(line);
    return true;
  }

  if (event == Event::Backspace) {
    while (!model.command_input.empty() &&
           (static_cast<unsigned char>(model.command_input.back()) & 0xC0) ==
               0x80) {
      model.command_input.pop_back();
    }
    if (!model.command_input.empty()) {
      model.command_input.pop_back();
    }
    return true;
  }

  if (event.is_character()) {
    model.command_input += event.character();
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

  // The help overlay is modal: it consumes every key until it is dismissed.
  if (model.show_help) {
    if (event == Event::Character('?') || event == Event::Escape ||
        event == Event::Character('q') || event == Event::Return) {
      model.show_help = false;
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
      model.buffer.moveTo(count);
      model.last_command = prefix + "g";
    } else {
      model.buffer.goHome();
      model.last_command = "g";
    }
    updated = true;
  }
  if (event == Event::Character('G')) {
    if (count > 0) {
      model.buffer.moveTo(count);
      model.last_command = prefix + "G";
    } else {
      model.buffer.goEnd();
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
    model.search_input.clear();
    model.status_message = "";
    model.move_count = 0;
    return true;
  }
  if (event == Event::Character(':')) {
    model.mode = InputMode::Command;
    model.command_input.clear();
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

  if (event == Event::Character('?')) {
    model.show_help = true;
    return true;
  }

  if (event == Event::Character('r')) {
    model.buffer.reload();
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
