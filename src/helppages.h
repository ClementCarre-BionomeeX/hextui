#pragma once

#include <string>
#include <vector>

// What `?` shows, as data rather than as layout.
//
// There is more to explain than fits on one screen now that search has a
// language of its own, so the overlay has pages and `<` and `>` walk them.
//
// The regex pages are also what the manual's SEARCH section is generated
// from. That section used to be a hand-written paragraph listing the same
// syntax, which is exactly the pair that drifts -- the key table was made a
// single source of truth in 0.2.0 for the same reason, after the keys had
// already drifted out of the documentation once.
struct HelpRow {
  // Left column: a key, or a piece of syntax. Empty means the row is prose
  // and `right` runs the full width.
  std::string left;
  std::string right;

  bool isProse() const { return left.empty(); }
};

struct HelpSection {
  std::string title;
  std::vector<HelpRow> rows;
};

struct HelpPage {
  std::string title;
  std::vector<HelpSection> sections;
};

// The three subjects, unsplit: the key map, the regex tutorial, the cheat
// sheet. Long enough to overflow a small terminal, which is what the function
// below is for.
const std::vector<HelpPage> &help_pages();

// Splits each of `pages` into as many display pages as it takes for none to
// exceed `max_rows` content lines, breaking only between sections.
//
// Done against the real height of the terminal rather than a guess, because
// the key map already outgrew the screen once without anyone noticing: the
// bottom sections, and the line saying further pages existed, were simply
// clipped away.
std::vector<HelpPage> paginate_help(const std::vector<HelpPage> &pages,
                                    size_t max_rows);

// The syntax table on its own, so the manual can list what the overlay lists.
const std::vector<HelpRow> &regex_syntax();

// The worked examples, likewise.
const std::vector<HelpRow> &regex_examples();

// Width of the widest left column on `page`, for padding. 0 when the page is
// all prose.
size_t help_left_width(const HelpPage &page);
