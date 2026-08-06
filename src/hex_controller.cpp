#include "hex_controller.h"

using namespace ftxui;

HexController::HexController(HexModel &model) : model(model) {}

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

bool HexController::processEvent(ftxui::Event const &event) {
  bool updated = false;

  if (event == Event::Custom) {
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

  // Handle number prefix (0-9), vim style: it multiplies the next command.
  if (event.is_character() && event.character().size() == 1 &&
      event.character()[0] >= '0' && event.character()[0] <= '9') {
    model.move_count = model.move_count * 10 + (event.character()[0] - '0');
    model.last_command = "";
    return true;
  }

  // Default move amount (1 if no prefix was set).
  const size_t amount = (model.move_count > 0) ? model.move_count : 1;
  model.move_count = 0; // Reset after execution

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

  // Search
  if (event == Event::Character('/')) {
    model.mode = InputMode::Search;
    model.search_input.clear();
    model.status_message = "";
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

  if (event == Event::Character('E')) {
    model.endianness = (model.endianness == Endianness::Little)
                           ? Endianness::Big
                           : Endianness::Little;
    model.last_command = "E";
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

  return updated;
}
