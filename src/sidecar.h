#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <vector>

// Notes kept beside a file, so what you worked out about it outlives the
// session.
//
// Reverse engineering is mostly bookkeeping: you decide that bytes 0x40-0x4f
// are a timestamp, and without somewhere to write that down you decide it
// again tomorrow. Marks and named ranges live in a small text file, chosen
// over anything binary so it can be read, edited and diffed by hand.
struct Note {
  size_t begin = 0;
  size_t end = 0; // Inclusive.
  std::string text;

  bool covers(size_t offset) const {
    return offset >= begin && offset <= end;
  }
  size_t length() const { return end - begin + 1; }
};

struct Sidecar {
  std::map<char, size_t> marks;
  std::vector<Note> notes; // Kept sorted by `begin`.

  // Search patterns typed at this file, oldest first. Kept here rather than in
  // one global list because the pattern that found something in this binary is
  // a finding about *this* binary.
  std::vector<std::string> searches;

  bool empty() const {
    return marks.empty() && notes.empty() && searches.empty();
  }
};

// How many search patterns a sidecar keeps. Old ones fall off the front.
constexpr size_t kSidecarSearchLimit = 32;

// Where notes go when neither HEXTUI_NOTES nor the usual XDG paths should
// decide it. Set once from the config file at startup; the environment is
// still consulted first.
void set_notes_directory(const std::string &directory);

// The file that holds `file`'s notes, or "" when there is nowhere to put it.
// Named after the file with a hash of its absolute path, so two files with the
// same basename in different directories do not collide.
std::string sidecar_path_for(const std::string &file);

// Text form. Round-trips: format(parse(x)) == x for anything format produced.
Sidecar parse_sidecar(const std::string &text);
std::string format_sidecar(const Sidecar &sidecar, const std::string &source);

bool load_sidecar(const std::string &path, Sidecar &out);
// Creates the parent directory if it is missing. False with a reason in
// `error`; the caller reports it rather than losing the notes silently.
bool save_sidecar(const std::string &path, const Sidecar &sidecar,
                  const std::string &source, std::string &error);

// Innermost note covering `offset`, or nullptr. The shortest one wins, so a
// note inside a larger region is the one reported.
const Note *note_at(const std::vector<Note> &notes, size_t offset);
