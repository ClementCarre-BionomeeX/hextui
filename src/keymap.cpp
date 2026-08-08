#include "keymap.h"

#include "helppages.h"

#include <algorithm>
#include <sstream>

const std::vector<KeySection> &keymap() {
  static const std::vector<KeySection> sections = {
      {"Movement",
       {
           {"h l, Left Right", "move one byte"},
           {"j k, Down Up", "move one row"},
           {"w b", "next / previous word start"},
           {"e", "end of word"},
           {"g G, Home End", "start / end of file"},
           {"<n>G", "go to offset n"},
           {"Ctrl-D Ctrl-U", "half a screen down / up"},
           {"Ctrl-F Ctrl-B", "a screen down / up"},
           {"zz zt zb", "put the cursor row centre / top / bottom"},
           {"<n><key>", "repeat: 12l moves 12 bytes right"},
       }},
      {"Search",
       {
           {"/", "search for bytes or text"},
           {"/re:<expr>", "search with a regular expression"},
           {"? then < >", "the regex tutorial and cheat sheet"},
           {"n N", "next / previous match"},
       }},
      // Key names here are ASCII on purpose: both renderers pad this column by
      // byte count, so an arrow glyph would misalign every row beside it.
      {"At the / and : prompt",
       {
           {"Left Right", "move the caret"},
           {"Ctrl-Left/Right", "move by words"},
           {"Ctrl-A Ctrl-E", "start / end of the line"},
           {"Up Down", "recall what you typed before"},
           {"Tab", "complete a command or a file name"},
           {"Ctrl-W", "delete the word before the caret"},
           {"Ctrl-U Ctrl-K", "delete to the start / end"},
       }},
      {"Marks and jumps",
       {
           {"m<a-z>", "set a mark here"},
           {"'<a-z>", "jump to a mark"},
           {"''", "back to where the last jump started"},
           {"Ctrl-O Tab", "back / forward along the jump list"},
       }},
      {"Structure",
       {
           {"s", "structure pane instead of the inspector"},
           {"P", "the whole file as one picture"},
           {"f F, ) (, ] [", "next / previous field boundary"},
           {":ksy <file>", "apply a Kaitai Struct schema"},
       }},
      {"Compare",
       {
           {":diff <file>", "compare against another file"},
           {"d D", "next / previous differing byte"},
       }},
      {"Selection",
       {
           {"v", "start / clear a selection"},
           {"y", "copy the selection to the clipboard"},
           {"Y", "cycle the copy format"},
           {"H #", "digests of the selection or the file"},
       }},
      {"Commands",
       {
           {":<n>, :0x1f4", "go to an offset"},
           {":$", "go to the last byte"},
           {":set columns=8", "set columns, or words=<n>"},
           {":w <file>", "write the selection out"},
           {":copy <fmt>", "copy as hex, c, python or base64"},
           {":export <f>", "write the screen out as HTML or SVG"},
           {":hash", "digests, same as #"},
           {":verify", "check the checksums the file declares"},
           {":verify <hex>", "check the file against a published digest"},
           {":verify sums <f>", "check it against a SHA256SUMS manifest"},
           {":note <text>", "annotate the selection"},
           {":delnote", "remove the note under the cursor"},
           {":marks, :notes", "list the marks, jumps and notes"},
           {":q", "quit"},
       }},
      {"View",
       {
           {"+ -", "add / remove a column"},
           {"Alt+ Alt-", "grow / shrink the word size"},
           {"c", "colour bytes by class"},
           {"%", "show the entropy ribbon"},
           {"M", "show the minimap"},
           {"r", "reload the file"},
       }},
      {"Inspector",
       {
           {"E", "toggle little / big endian"},
           {"B", "cycle the number base"},
       }},
      {"Other",
       {
           {"?", "show this help"},
           {"q", "quit"},
       }},
  };
  return sections;
}

size_t keymap_key_width() {
  size_t width = 0;
  for (const auto &section : keymap()) {
    for (const auto &binding : section.bindings) {
      width = std::max(width, binding.keys.size());
    }
  }
  return width;
}

namespace {

// roff treats a leading '.' or '\'' as a request, and '\' as an escape.
std::string roff_escape(const std::string &text) {
  std::string out;
  for (const char c : text) {
    if (c == '\\') {
      out += "\\e";
    } else {
      out += c;
    }
  }
  if (!out.empty() && (out[0] == '.' || out[0] == '\'')) {
    out.insert(out.begin(), '\\');
    out.insert(out.begin() + 1, '&');
  }
  return out;
}

} // namespace

std::string manpage(const std::string &version) {
  std::ostringstream out;

  out << ".TH HEXTUI 1 \"\" \"hextui " << version << "\" \"User Commands\"\n"
      << ".SH NAME\n"
      << "hextui \\- a vim-flavoured hex viewer for the terminal\n"
      << ".SH SYNOPSIS\n"
      << ".B hextui\n"
      << "[\\fB\\-k\\fR \\fIschema.ksy\\fR]\n"
      << ".I file\n"
      << "[\\fIfile-to-compare-against\\fR]\n"
      << ".br\n"
      << ".B hextui\n"
      << ".B \\-\n"
      << ".br\n"
      << ".B hextui\n"
      << "[\\fB\\-h\\fR|\\fB\\-\\-help\\fR] [\\fB\\-V\\fR|\\fB\\-\\-version\\fR]"
      << " [\\fB\\-\\-man\\fR]\n"
      << ".SH DESCRIPTION\n"
      << "Opens a binary file and moves through it with the keys you already\n"
      << "use. The file is watched while it is open, so writes from another\n"
      << "process appear on their own.\n"
      << ".PP\n"
      << "Nothing in hextui modifies the file you opened.\n"
      << ".PP\n"
      << "Given a second file, hextui compares the two: differing bytes are\n"
      << "highlighted and\n.B d\nand\n.B D\nstep between them.\n"
      << ".PP\n"
      << "A single\n.B \\-\n"
      << "reads standard input. A pipe cannot be seeked, so the data is\n"
      << "spooled to a temporary file first and removed on exit.\n"
      << ".SH OPTIONS\n"
      << ".TP\n.BR \\-k \" \\fIfile\\fR, \" \\-\\-ksy \" \\fIfile\\fR\n"
      << "Apply a Kaitai Struct schema, overriding the built-in parsers and\n"
      << "the search path. hextui refuses to start if the schema does not fit\n"
      << "the file, rather than falling back silently.\n"
      << ".TP\n.BR \\-h \", \" \\-\\-help\nShow a summary of the keys.\n"
      << ".TP\n.BR \\-V \", \" \\-\\-version\nShow the version.\n"
      << ".TP\n.B \\-\\-man\nWrite this manual page to standard output.\n";

  out << ".SH KEYS\n";
  for (const auto &section : keymap()) {
    out << ".SS " << roff_escape(section.title) << "\n";
    for (const auto &binding : section.bindings) {
      out << ".TP\n.B " << roff_escape(binding.keys) << "\n"
          << roff_escape(binding.description) << "\n";
    }
  }

  out << ".SH SEARCH\n"
      << "The\n.B /\nquery line accepts hex bytes\n"
      << "(\\fIde ad be ef\\fR), single-byte wildcards (\\fI4f ?? 4f\\fR),\n"
      << "quoted text (\\fI\"PNG\"\\fR) or a regular expression prefixed with\n"
      << "\\fBre:\\fR (\\fIre:https?://[a-z./]+\\fR). Searching covers the\n"
      << "whole file and wraps at the ends.\n"
      << ".PP\n"
      << "The dialect runs over raw bytes, and is the one the\n.B ?\n"
      << "overlay documents -- both are generated from the same table, so\n"
      << "neither can describe syntax the other does not have.\n";

  for (const HelpRow &row : regex_syntax()) {
    out << ".TP\n.B " << roff_escape(row.left) << "\n"
        << roff_escape(row.right) << "\n";
  }

  out << ".PP\n"
      << "Some expressions worth stealing:\n";
  for (const HelpRow &row : regex_examples()) {
    out << ".TP\n.B " << roff_escape(row.left) << "\n"
        << roff_escape(row.right) << "\n";
  }

  out << ".PP\n"
      << "There are no backreferences and no lookaround. That is deliberate:\n"
      << "without them the matcher is linear in the size of the file, so no\n"
      << "pattern -- however badly written -- can make hextui hang on a file\n"
      << "someone else produced. A single match is capped at 4096 bytes.\n"
      << ".SH STRUCTURE\n"
      << "For PNG, JPEG, GIF, ELF, ZIP, RIFF and BMP, hextui follows the\n"
      << "container's own lengths through the file and names the field under\n"
      << "the cursor. Further formats can be described in Kaitai Struct\n"
      << ".RI ( .ksy )\n"
      << "files; see FILES.\n"
      << ".SH VERIFYING\n"
      << "Two different questions, both spelled\n.BR :verify .\n"
      << ".TP\n.B :verify\n"
      << "Checks the checksums the file declares about\\fIitself\\fR -- PNG\n"
      << "chunk CRCs, stored ZIP entries. A mismatch says where the file is\n"
      << "damaged.\n"
      << ".TP\n.B :verify <digest>\n"
      << "Checks the whole file against a digest published somewhere else.\n"
      << "The algorithm is taken from the length, so pasting is enough;\n"
      << "\\fB:verify sha256 <digest>\\fR says it explicitly. Spaces, colons\n"
      << "and a leading \\fBSHA256:\\fR are ignored, because that is how a\n"
      << "digest arrives when it is copied off a page.\n"
      << ".TP\n.B :verify sums <file>\n"
      << "Checks it against a manifest in the format\n.BR sha256sum ,\n"
      << ".B md5sum\n"
      << "and\n.B sha1sum\n"
      << "write, matching on the file's name. Two entries with the same base\n"
      << "name match nothing rather than the wrong one.\n"
      << ".PP\n"
      << "A digest that is not the right length for any algorithm hextui\n"
      << "computes is refused rather than reported as a failure: telling\n"
      << "someone their file is wrong when they pasted half a digest would\n"
      << "be worse than saying nothing.\n"
      << ".SH EXPORTING\n"
      << ".B :export file.html\n"
      << "writes the screen itself out, colours and all, as a standalone\n"
      << "document with nothing to fetch. An\n.I .svg\n"
      << "name produces SVG instead. This is the picture, not the bytes:\n"
      << ".B :w\n"
      << "and\n.B :copy\n"
      << "are the ones that write out what you selected. A terminal\n"
      << "screenshot cannot be searched and a bug report with the field tree\n"
      << "in it is worth more than one without.\n"
      << ".SH CONFIGURATION\n"
      << "An optional YAML file sets the defaults. Absent is the normal case;\n"
      << "present but wrong is not, so an unknown key or an unusable value is\n"
      << "reported in the status bar rather than ignored.\n"
      << ".PP\n"
      << ".EX\n"
      << "columns: 4        # groups per row\n"
      << "words: 4          # bytes per group\n"
      << "colour: true      # colour bytes by class\n"
      << "entropy: false    # show the entropy ribbon\n"
      << "minimap: false    # show the minimap\n"
      << "mmap: true        # map files instead of reading a window\n"
      << "endian: little    # or big\n"
      << "base: decimal     # or hex, binary, octal\n"
      << "export: hex       # or c, python, base64\n"
      << "formats: ~/schemas\n"
      << "notes: ~/notes\n"
      << "theme:\n"
      << "  zero: graydark\n"
      << "  whitespace: green\n"
      << "  printable: cyan\n"
      << "  control: magenta\n"
      << "  high: yellow\n"
      << "  note: purple\n"
      << "  diff: red\n"
      << "  selection: blue\n"
      << "  match: yellowlight\n"
      << "  entropy_high: red\n"
      << "  entropy_mid: yellow\n"
      << "  entropy_low: green\n"
      << "  entropy_flat: graydark\n"
      << ".EE\n"
      << ".PP\n"
      << "Colours are the usual names -- black, blue, bluelight, cyan,\n"
      << "cyanlight, green, greenlight, graydark, graylight, magenta,\n"
      << "magentalight, purple, red, redlight, white, yellow, yellowlight,\n"
      << "default -- or an explicit \\fB#rrggbb\\fR.\n"
      << ".SH FILES\n"
      << ".TP\n.I $XDG_CONFIG_HOME/hextui/config.yaml\n"
      << "Settings; see CONFIGURATION.\n"
      << ".TP\n.I $XDG_CONFIG_HOME/hextui/formats/*.ksy\n"
      << "Kaitai Struct schemas, matched against a file by extension.\n"
      << ".TP\n.I $XDG_DATA_HOME/hextui/notes/\n"
      << "Marks, annotations and past search patterns, one file per file\n"
      << "inspected.\n"
      << ".SH ENVIRONMENT\n"
      << "Each of these wins over the config file, so a one-off override on\n"
      << "the command line does what it looks like it does.\n"
      << ".TP\n.B HEXTUI_CONFIG\n"
      << "Path to the config file, replacing the location above.\n"
      << ".TP\n.B HEXTUI_FORMATS\n"
      << "Directory searched for .ksy schemas before the ones above.\n"
      << ".TP\n.B HEXTUI_NOTES\n"
      << "Directory holding marks and annotations.\n"
      << ".TP\n.B HEXTUI_NO_MMAP\n"
      << "Set to anything but 0 to read files a window at a time instead of\n"
      << "mapping them. Mapping is the default and is what makes jumping\n"
      << "about a large file free; turn it off if the filesystem behaves\n"
      << "oddly under mmap.\n"
      << ".SH EXIT STATUS\n"
      << "0 on success, 1 if the file cannot be opened.\n";

  return out.str();
}

std::string keymap_to_text() {
  const size_t width = keymap_key_width();

  std::ostringstream out;
  bool first = true;
  for (const auto &section : keymap()) {
    if (!first) {
      out << "\n";
    }
    first = false;

    out << section.title << ":\n";
    for (const auto &binding : section.bindings) {
      out << "  " << binding.keys
          << std::string(width - binding.keys.size() + 2, ' ')
          << binding.description << "\n";
    }
  }
  return out.str();
}
