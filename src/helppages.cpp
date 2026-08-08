#include "helppages.h"

#include "keymap.h"

#include <algorithm>

namespace {

size_t section_height(const HelpSection &section) {
  // A title, its rows, and the blank line that follows it.
  return section.rows.size() + (section.title.empty() ? 1 : 2);
}

// The key map, turned into a help page. Generated rather than restated, so
// the overlay cannot disagree with `--help` or the manual.
HelpPage keys_page() {
  HelpPage page;
  page.title = "Keys";
  for (const KeySection &section : keymap()) {
    HelpSection out;
    out.title = section.title;
    for (const KeyBinding &binding : section.bindings) {
      out.rows.push_back({binding.keys, binding.description});
    }
    page.sections.push_back(std::move(out));
  }
  return page;
}

HelpPage regex_intro_page() {
  HelpPage page;
  page.title = "Searching with a regular expression";

  HelpSection how;
  how.title = "Start the query with re:";
  how.rows = {
      {"/de ad be ef", "those four bytes"},
      {"/4f ?? 4f", "?? is any single byte"},
      {"/\"PNG\"", "the bytes of that text"},
      {"/re:[a-z]+", "a regular expression -- everything after re: is one"},
      {"", ""},
      {"", "As ever, the search covers the whole file and wraps; n and N"},
      {"", "step through matches, and every one on screen is tinted."},
  };
  page.sections.push_back(std::move(how));

  HelpSection examples;
  examples.title = "Worth stealing";
  examples.rows = regex_examples();
  page.sections.push_back(std::move(examples));

  HelpSection notes;
  notes.title = "Worth knowing";
  notes.rows = {
      {"", "A byte engine, not a text one: . matches any byte at all, NUL"},
      {"", "and newline included, and a class may hold \\x80-\\xff."},
      {"", ""},
      {"", "^ and $ are the ends of the FILE. A binary has no lines."},
      {"", ""},
      {"", "No backreferences and no lookaround -- that is what keeps"},
      {"", "matching linear, so no expression can make hextui hang on a"},
      {"", "file someone else wrote. One match is capped at 4096 bytes."},
  };
  page.sections.push_back(std::move(notes));

  return page;
}

HelpPage regex_cheatsheet_page() {
  HelpPage page;
  page.title = "Regular expression cheat sheet";

  HelpSection matching;
  matching.title = "One byte";
  matching.rows = {
      {".", "any byte, including NUL and newline"},
      {"[abc]", "one of these"},
      {"[^abc]", "any byte except these"},
      {"[a-z]", "a range; combine them, as in [A-Za-z0-9_]"},
      {"\\d  \\D", "a digit / anything but a digit"},
      {"\\w  \\W", "letter, digit or underscore / anything else"},
      {"\\s  \\S", "whitespace / anything else"},
      {"\\xNN", "one byte by hex value, as in \\x89"},
      {"\\n \\r \\t \\0", "newline, carriage return, tab, NUL"},
      {"\\. \\\\ \\[ \\*", "a literal . \\ [ * -- backslash any punctuation"},
  };
  page.sections.push_back(std::move(matching));

  HelpSection repeats;
  repeats.title = "How many";
  repeats.rows = {
      {"x*", "zero or more"},
      {"x+", "one or more"},
      {"x?", "none or one"},
      {"x{3}", "exactly three"},
      {"x{2,}", "two or more"},
      {"x{2,5}", "between two and five"},
      {"x*?  x+?", "the same, but as few as possible (lazy)"},
  };
  page.sections.push_back(std::move(repeats));

  HelpSection grouping;
  grouping.title = "Putting it together";
  grouping.rows = {
      {"ab|cd", "either side"},
      {"(ab)+", "group, then repeat the group"},
      {"(?:ab)", "the same -- nothing here captures, so both spellings work"},
      {"^   $", "the start / the end of the file"},
      {"(?i)", "at the very front: ignore ASCII case"},
  };
  page.sections.push_back(std::move(grouping));

  return page;
}

} // namespace

const std::vector<HelpRow> &regex_examples() {
  static const std::vector<HelpRow> rows = {
      {"re:[ -~]{8,}", "runs of printable text -- strings(1), in place"},
      {"re:https?://[^ \"]+", "URLs"},
      {"re:[0-9]+\\.[0-9]+\\.[0-9]+", "version numbers like 1.22.333"},
      {"re:(?i)password|secret", "either word, in any case"},
      {"re:\\x89PNG", "a magic number: hex escapes and text together"},
      {"re:^\\x7fELF", "...but only if the file starts with it"},
      {"re:[A-Za-z]:\\\\", "a Windows drive letter"},
      {"re:\\x00{16,}", "a run of at least sixteen zero bytes"},
  };
  return rows;
}

const std::vector<HelpRow> &regex_syntax() {
  static const std::vector<HelpRow> rows = [] {
    std::vector<HelpRow> out;
    for (const HelpSection &section : regex_cheatsheet_page().sections) {
      for (const HelpRow &row : section.rows) {
        if (!row.isProse()) {
          out.push_back(row);
        }
      }
    }
    return out;
  }();
  return rows;
}

const std::vector<HelpPage> &help_pages() {
  static const std::vector<HelpPage> pages = {
      keys_page(),
      regex_intro_page(),
      regex_cheatsheet_page(),
  };
  return pages;
}

std::vector<HelpPage> paginate_help(const std::vector<HelpPage> &pages,
                                    size_t max_rows) {
  // Below this nothing readable fits anyway, and splitting further would only
  // produce pages holding a heading.
  if (max_rows < 6) {
    max_rows = 6;
  }

  std::vector<HelpPage> out;
  for (const HelpPage &page : pages) {
    HelpPage current;
    current.title = page.title;
    size_t height = 0;

    for (const HelpSection &section : page.sections) {
      const size_t needed = section_height(section);
      // A section taller than a whole page gets one to itself; there is
      // nothing better to do with it, and none currently are.
      if (!current.sections.empty() && height + needed > max_rows) {
        out.push_back(std::move(current));
        current = HelpPage{};
        current.title = page.title + " (more)";
        height = 0;
      }
      height += needed;
      current.sections.push_back(section);
    }
    if (!current.sections.empty()) {
      out.push_back(std::move(current));
    }
  }
  return out;
}

size_t help_left_width(const HelpPage &page) {
  size_t width = 0;
  for (const HelpSection &section : page.sections) {
    for (const HelpRow &row : section.rows) {
      width = std::max(width, row.left.size());
    }
  }
  return width;
}
