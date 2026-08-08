#pragma once

#include "reader.h"
#include "structure.h"
#include "yaml.h"

#include <string>
#include <vector>

// Kaitai Struct schemas, read at runtime.
//
// Seven hand-written parsers were the right way to prove the structure pane
// earns its place. They are the wrong way to reach the eighth. Kaitai's public
// library already describes hundreds of formats declaratively, so a .ksy file
// dropped in the search path adds a format without touching the program.
//
// This reads a subset of the language, chosen to cover the shape of a
// container format rather than to be complete:
//
//   supported   meta (id, title, endian, file-extension), seq, types, the
//               fixed-width numeric and float types, str/strz, bytes, size,
//               contents, repeat (expr and eos), if, and integer expressions
//               over previously-parsed fields in the same type
//   ignored     doc, enum values (the raw number is shown instead)
//   refused     instances, switch-on types, bit-sized integers, process,
//               imports, _io/_root/_parent expressions
//
// A schema using something in the last group is reported, not half-applied:
// the note appears in the structure pane, so a partial reading never passes
// for a complete one.
struct KsySpec {
  std::string id;
  std::string title;
  std::vector<std::string> extensions;
  bool big_endian = false;

  YamlNode root;
  std::string path; // Where it came from, for diagnostics.

  bool valid() const { return !id.empty(); }
};

// Reads a schema. Returns false with a reason in `error`.
bool load_ksy(const std::string &text, KsySpec &out, std::string &error);
bool load_ksy_file(const std::string &path, KsySpec &out, std::string &error);

// Applies a schema to a file. Anything the interpreter could not follow lands
// in `Structure::note` rather than being skipped silently.
Structure apply_ksy(const KsySpec &spec, const BlockReader &read,
                    size_t file_size);

// Directories searched for *.ksy, in order: $HEXTUI_FORMATS, then
// $XDG_CONFIG_HOME (or ~/.config)/hextui/formats, then ./formats.
// An extra directory to look in, from the config file. Searched after
// HEXTUI_FORMATS and before the XDG location. Set once at startup.
void set_formats_directory(const std::string &directory);

std::vector<std::string> ksy_search_paths();

// Every schema that loads from `directory`. Unreadable ones are skipped.
std::vector<KsySpec> load_ksy_directory(const std::string &directory);

// Every schema in the search path.
std::vector<KsySpec> load_ksy_path();

// The schema matching `filename`'s extension, or nullptr. Extension only:
// guessing from content is what the built-in signatures already do, and a
// wrong guess here would produce a confident, wrong field tree.
const KsySpec *choose_ksy(const std::vector<KsySpec> &specs,
                          const std::string &filename);
