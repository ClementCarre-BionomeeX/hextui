#include "sidecar.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace {

std::string trim(const std::string &text) {
  size_t begin = 0, end = text.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) {
    ++begin;
  }
  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
    --end;
  }
  return text.substr(begin, end - begin);
}

// FNV-1a. Not a checksum, just a short stable name for a path.
uint64_t hash_path(const std::string &text) {
  uint64_t hash = 1469598103934665603ull;
  for (const char c : text) {
    hash ^= static_cast<unsigned char>(c);
    hash *= 1099511628211ull;
  }
  return hash;
}

// Set once from the config file. The environment is checked first, so a
// one-off `HEXTUI_NOTES=… hextui f` still wins over what the file says.
std::string configured_notes_directory;

std::string notes_directory() {
  if (const char *override_dir = std::getenv("HEXTUI_NOTES")) {
    if (*override_dir != '\0') {
      return override_dir;
    }
  }
  if (!configured_notes_directory.empty()) {
    return configured_notes_directory;
  }
  if (const char *xdg = std::getenv("XDG_DATA_HOME")) {
    if (*xdg != '\0') {
      return std::string(xdg) + "/hextui/notes";
    }
  }
  if (const char *home = std::getenv("HOME")) {
    if (*home != '\0') {
      return std::string(home) + "/.local/share/hextui/notes";
    }
  }
  return "";
}

// Keeps a recognisable name in the filename without letting a path separator
// or anything exotic through.
std::string sanitise(const std::string &name) {
  std::string out;
  for (const char c : name) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (std::isalnum(u) || c == '.' || c == '-' || c == '_') {
      out += c;
    } else {
      out += '_';
    }
    if (out.size() >= 48) {
      break;
    }
  }
  return out.empty() ? "file" : out;
}

std::string to_hex(uint64_t value) {
  std::ostringstream out;
  out << std::hex << value;
  return out.str();
}

} // namespace

void set_notes_directory(const std::string &directory) {
  configured_notes_directory = directory;
}

std::string sidecar_path_for(const std::string &file) {
  const std::string directory = notes_directory();
  if (directory.empty()) {
    return "";
  }

  std::error_code code;
  // The absolute path is what identifies the file; two files with the same
  // basename must not share notes.
  std::string absolute = std::filesystem::absolute(file, code).string();
  if (code) {
    absolute = file;
  }

  const std::string base =
      sanitise(std::filesystem::path(file).filename().string());
  return directory + "/" + base + "-" + to_hex(hash_path(absolute)) + ".notes";
}

Sidecar parse_sidecar(const std::string &text) {
  Sidecar sidecar;

  std::istringstream stream(text);
  std::string line;
  while (std::getline(stream, line)) {
    const std::string trimmed = trim(line);
    if (trimmed.empty() || trimmed[0] == '#') {
      continue;
    }

    std::istringstream fields(trimmed);
    std::string verb;
    fields >> verb;

    if (verb == "mark") {
      std::string letter;
      long long offset = 0;
      if ((fields >> letter >> offset) && letter.size() == 1 && offset >= 0) {
        sidecar.marks[letter[0]] = static_cast<size_t>(offset);
      }
      continue;
    }

    if (verb == "note") {
      long long begin = 0, end = 0;
      if (!(fields >> begin >> end) || begin < 0 || end < begin) {
        continue;
      }
      std::string rest;
      std::getline(fields, rest);
      Note note;
      note.begin = static_cast<size_t>(begin);
      note.end = static_cast<size_t>(end);
      note.text = trim(rest);
      sidecar.notes.push_back(std::move(note));
      continue;
    }
    if (verb == "search") {
      // The rest of the line verbatim, minus the single space after the verb:
      // a pattern may legitimately contain quotes, spaces and `#`.
      std::string rest;
      std::getline(fields, rest);
      if (!rest.empty() && rest[0] == ' ') {
        rest.erase(0, 1);
      }
      if (!rest.empty()) {
        sidecar.searches.push_back(rest);
      }
      continue;
    }
    // Anything else is from a newer version, or a typo. Leave it alone.
  }

  if (sidecar.searches.size() > kSidecarSearchLimit) {
    sidecar.searches.erase(
        sidecar.searches.begin(),
        sidecar.searches.begin() +
            static_cast<long>(sidecar.searches.size() - kSidecarSearchLimit));
  }

  std::stable_sort(sidecar.notes.begin(), sidecar.notes.end(),
                   [](const Note &a, const Note &b) {
                     return a.begin < b.begin;
                   });
  return sidecar;
}

std::string format_sidecar(const Sidecar &sidecar, const std::string &source) {
  std::ostringstream out;
  out << "# hextui notes\n";
  if (!source.empty()) {
    out << "# for " << source << "\n";
  }

  for (const auto &entry : sidecar.marks) {
    out << "mark " << entry.first << " " << entry.second << "\n";
  }
  for (const Note &note : sidecar.notes) {
    // A newline in the text would break the line format on the way back in.
    std::string text = note.text;
    std::replace(text.begin(), text.end(), '\n', ' ');
    std::replace(text.begin(), text.end(), '\r', ' ');
    out << "note " << note.begin << " " << note.end << " " << text << "\n";
  }

  // Oldest first, and only the tail: this file is meant to stay readable by
  // hand, and an unbounded transcript of every search would swamp the notes.
  size_t first = 0;
  if (sidecar.searches.size() > kSidecarSearchLimit) {
    first = sidecar.searches.size() - kSidecarSearchLimit;
  }
  for (size_t i = first; i < sidecar.searches.size(); ++i) {
    std::string pattern = sidecar.searches[i];
    std::replace(pattern.begin(), pattern.end(), '\n', ' ');
    std::replace(pattern.begin(), pattern.end(), '\r', ' ');
    pattern = trim(pattern);
    if (!pattern.empty()) {
      out << "search " << pattern << "\n";
    }
  }
  return out.str();
}

bool load_sidecar(const std::string &path, Sidecar &out) {
  if (path.empty()) {
    return false;
  }
  std::ifstream file(path);
  if (!file) {
    return false; // Absent is the normal case, not an error.
  }
  std::ostringstream buffer;
  buffer << file.rdbuf();
  out = parse_sidecar(buffer.str());
  return true;
}

bool save_sidecar(const std::string &path, const Sidecar &sidecar,
                  const std::string &source, std::string &error) {
  if (path.empty()) {
    error = "no directory to store notes in (set HEXTUI_NOTES or HOME)";
    return false;
  }

  std::error_code code;
  std::filesystem::create_directories(
      std::filesystem::path(path).parent_path(), code);
  if (code) {
    error = "cannot create the notes directory: " + code.message();
    return false;
  }

  // Nothing to remember: remove the file rather than leaving an empty one.
  if (sidecar.empty()) {
    std::filesystem::remove(path, code);
    return true;
  }

  std::ofstream file(path, std::ios::trunc);
  if (!file) {
    error = "cannot write " + path;
    return false;
  }
  file << format_sidecar(sidecar, source);
  if (!file) {
    error = "failed writing " + path;
    return false;
  }
  return true;
}

const Note *note_at(const std::vector<Note> &notes, size_t offset) {
  const Note *best = nullptr;
  for (const Note &note : notes) {
    if (!note.covers(offset)) {
      continue;
    }
    // The tightest range is the most specific thing said about this byte.
    if (best == nullptr || note.length() < best->length()) {
      best = &note;
    }
  }
  return best;
}
