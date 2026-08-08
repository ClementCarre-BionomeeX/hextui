#include "hex_model.h"
#include "magic.h"
#include "snapshot.h"
#include "theme.h"

#include <algorithm>
#include <bit>

HexModel::HexModel(const std::string &filename, ftxui::ScreenInteractive &screen)
    : screen(screen), buffer(filename, [this]() {
        this->screen.PostEvent(ftxui::Event::Custom);
      }) {
  // 264 bytes covers every signature we know, including tar's at offset 257.
  const std::vector<uint8_t> head = buffer.readRange(0, 264);
  format_name = identify_format(head.data(), head.size());
  loadStructure();
  loadNotes();
}

void HexModel::applyConfig(const Config &loaded) {
  config = loaded;

  columns = loaded.columns;
  word_size = loaded.words;
  colour_bytes = loaded.colour;
  show_entropy = loaded.entropy;
  show_minimap = loaded.minimap;
  endianness = loaded.endianness;
  number_base = loaded.base;
  export_format = loaded.export_format;

  // Not silently: a setting that could not be used is worth a line in the
  // status bar, or it looks like the file was ignored altogether.
  if (!loaded.warnings.empty()) {
    status_message = "config: " + loaded.warnings.front();
    if (loaded.warnings.size() > 1) {
      status_message += "  (+" + std::to_string(loaded.warnings.size() - 1) +
                        " more)";
    }
  }
}

void HexModel::loadNotes() {
  sidecar_path = sidecar_path_for(buffer.filename());

  Sidecar sidecar;
  if (!load_sidecar(sidecar_path, sidecar)) {
    return; // No notes yet is the normal case, not a failure.
  }

  notes = std::move(sidecar.notes);
  for (const auto &entry : sidecar.marks) {
    marks.set(entry.first, entry.second);
  }
  search_history.replace(sidecar.searches);
}

bool HexModel::saveNotes(std::string &error) {
  Sidecar sidecar;
  sidecar.marks = marks.all();
  sidecar.notes = notes;
  sidecar.searches = search_history.entries();
  return save_sidecar(sidecar_path, sidecar, buffer.filename(), error);
}

void HexModel::addNote(size_t begin, size_t end, const std::string &text) {
  Note note;
  note.begin = begin;
  note.end = end;
  note.text = text;

  notes.push_back(std::move(note));
  std::stable_sort(notes.begin(), notes.end(),
                   [](const Note &a, const Note &b) {
                     return a.begin < b.begin;
                   });
}

bool HexModel::removeNoteAt(size_t offset) {
  const Note *target = note_at(notes, offset);
  if (target == nullptr) {
    return false;
  }
  // note_at returns a pointer into `notes`, so the index is its distance.
  const size_t index = static_cast<size_t>(target - notes.data());
  notes.erase(notes.begin() + static_cast<long>(index));
  return true;
}

void HexModel::loadStructure() {
  structure = parse_structure(buffer.blockReader(), buffer.fileSize());
  ksy_in_use.clear();

  // Only reach for a schema when nothing built in recognised the file. The
  // built-in parsers are the tested ones; a .ksy is there to cover formats
  // they do not know, not to quietly replace them.
  if (structure.empty()) {
    if (ksy_specs.empty()) {
      ksy_specs = load_ksy_path();
    }
    const KsySpec *spec = choose_ksy(ksy_specs, buffer.filename());
    if (spec != nullptr) {
      Structure fromSchema =
          apply_ksy(*spec, buffer.blockReader(), buffer.fileSize());
      if (!fromSchema.empty()) {
        structure = std::move(fromSchema);
        ksy_in_use = spec->path;
      }
    }
  }

  // A parsed container is a better description than a signature match, and it
  // is the one that names the variant: "RIFF (WAVE)" rather than "RIFF".
  if (!structure.format.empty()) {
    format_name = structure.format;
  }

  // Checking the declared checksums is one pass over the file. Worth doing up
  // front so the structure pane can mark the fields, but not on something so
  // large that opening it would stall.
  constexpr size_t kVerifyLimit = 64u << 20;
  checksums.clear();
  if (buffer.fileSize() <= kVerifyLimit) {
    runVerify();
  }
}

void HexModel::runVerify() {
  checksums = verify_checksums(structure, buffer.blockReader(),
                               buffer.fileSize());
}

const ChecksumCheck *HexModel::checkAt(size_t offset) const {
  for (const ChecksumCheck &check : checksums) {
    if (check.offset == offset) {
      return &check;
    }
  }
  return nullptr;
}

bool HexModel::applyKsyFile(const std::string &path, std::string &error) {
  KsySpec spec;
  if (!load_ksy_file(path, spec, error)) {
    return false;
  }

  Structure fromSchema =
      apply_ksy(spec, buffer.blockReader(), buffer.fileSize());
  if (fromSchema.empty()) {
    error = "schema '" + spec.id + "' matched nothing in this file";
    if (!fromSchema.note.empty()) {
      error += " (" + fromSchema.note + ")";
    }
    return false;
  }

  structure = std::move(fromSchema);
  ksy_in_use = path;
  if (!structure.format.empty()) {
    format_name = structure.format;
  }
  return true;
}

bool HexModel::openOther(const std::string &path, std::string &error) {
  std::unique_ptr<Buffer> opened;
  try {
    opened = std::make_unique<Buffer>(path, [this]() {
      this->screen.PostEvent(ftxui::Event::Custom);
    });
  } catch (const std::exception &e) {
    error = e.what();
    return false; // The existing comparison, if any, survives.
  }

  other = std::move(opened);
  diff_self.read = buffer.blockReader();
  diff_self.size = buffer.fileSize();
  diff_other.read = other->blockReader();
  diff_other.size = other->fileSize();
  return true;
}

void HexModel::closeOther() {
  other.reset();
  diff_self = DiffFile{};
  diff_other = DiffFile{};
}

void HexModel::refreshMinimap(size_t rows) {
  const size_t size = buffer.fileSize();
  if (rows == minimap_rows && size == minimap_file_size && !minimap.empty()) {
    return;
  }
  minimap_rows = rows;
  minimap_file_size = size;
  minimap = build_minimap(buffer.blockReader(), size, rows);
}

void HexModel::refreshPicture(size_t side) {
  const size_t size = buffer.fileSize();
  if (side == picture_side && size == picture_file_size && !picture.empty()) {
    return;
  }
  picture_side = side;
  picture_file_size = size;

  // The picture draws in the same five byte classes the hex pane does, so
  // that a colour means the same thing in both. Resolved from the theme here
  // rather than in picture.cpp, which has no business knowing about FTXUI.
  const auto rgb = [this](const std::string &name, ftxui::Color fallback) {
    PictureColours::Rgb out;
    const ftxui::Color colour = colour_or(name, fallback);
    if (!colour_to_rgb(colour, /*background=*/false, out.red, out.green,
                       out.blue)) {
      out = {0x80, 0x80, 0x80};
    }
    return out;
  };

  PictureColours colours;
  colours.zero = rgb(config.theme.zero, ftxui::Color::GrayDark);
  colours.whitespace = rgb(config.theme.whitespace, ftxui::Color::Green);
  colours.printable = rgb(config.theme.printable, ftxui::Color::Cyan);
  colours.control = rgb(config.theme.control, ftxui::Color::Magenta);
  colours.high = rgb(config.theme.high, ftxui::Color::Yellow);

  picture = build_picture(buffer.blockReader(), size, side, colours);
}

bool HexModel::selectionRange(size_t &begin, size_t &end) const {
  if (!selecting) {
    return false;
  }
  const size_t cursor = buffer.getAbsoluteCursor();
  begin = std::min(selection_anchor, cursor);
  end = std::max(selection_anchor, cursor);
  return true;
}

size_t HexModel::rowsPerScreen() const {
  const int height = content_box_.y_max - content_box_.y_min;
  if (height > 2) {
    // Two rows go to the border, one to the column ruler.
    return static_cast<size_t>(height - 2);
  }
  return viewport_size > 0 ? viewport_size : 1;
}

void HexModel::scrollTo(size_t row_offset) {
  const size_t bytes_per_row = bytesPerRow();
  if (bytes_per_row == 0) {
    return;
  }
  viewport_offset = (row_offset / bytes_per_row) * bytes_per_row;
}

void HexModel::adjustViewport() {
  if (content_box_.y_max <= content_box_.y_min) {
    return; // Box not initialized yet; skip adjustment.
  }

  const size_t measured = rowsPerScreen();
  if (measured != viewport_size) {
    // The box is reflected from the previous frame, and the first one measured
    // is the full-screen "Loading" layout, which is taller than the data pane
    // by the height of the title and status bars. So the first real frame is
    // laid out for too many rows and quietly clipped: the rows past the bottom
    // are computed, and anything scaled to the viewport -- the minimap most
    // visibly -- is drawn to a height the screen does not have.
    //
    // Asking for one more frame settles it. The sequence only shrinks, so it
    // converges rather than oscillating.
    viewport_size = measured;
    screen.PostEvent(ftxui::Event::Custom);
  }

  const size_t bytes_per_row = bytesPerRow();
  if (bytes_per_row == 0) {
    return;
  }

  // Round the on-screen byte count up to a power of two, so the three-chunk
  // window Buffer keeps resident always covers at least a full screen.
  const size_t number_of_char = bytes_per_row * viewport_size;
  buffer.setChunkSize(std::bit_ceil(number_of_char));

  const size_t cursor_row = buffer.getAbsoluteCursor() / bytes_per_row;
  const size_t viewport_row_start = viewport_offset / bytes_per_row;
  const size_t viewport_row_end = viewport_row_start + viewport_size;

  if (cursor_row < viewport_row_start) {
    viewport_offset = cursor_row * bytes_per_row;
  } else if (cursor_row >= viewport_row_end) {
    viewport_offset = (cursor_row - (viewport_size - 1)) * bytes_per_row;
  }
}
