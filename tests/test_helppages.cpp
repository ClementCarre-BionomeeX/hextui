#include "helppages.h"
#include "keymap.h"
#include "regexp.h"
#include "search.h"
#include "test_harness.h"

#include <set>
#include <string>
#include <vector>

namespace {

size_t page_height(const HelpPage &page) {
  size_t height = 0;
  for (const HelpSection &section : page.sections) {
    height += section.rows.size() + (section.title.empty() ? 1 : 2);
  }
  return height;
}

size_t total_rows(const std::vector<HelpPage> &pages) {
  size_t rows = 0;
  for (const HelpPage &page : pages) {
    for (const HelpSection &section : page.sections) {
      rows += section.rows.size();
    }
  }
  return rows;
}

} // namespace

TEST(help_has_the_three_subjects) {
  const std::vector<HelpPage> &pages = help_pages();
  CHECK_EQ(pages.size(), size_t{3});
  CHECK_EQ(pages[0].title, std::string("Keys"));
  CHECK(pages[1].title.find("regular expression") != std::string::npos);
  CHECK(pages[2].title.find("cheat sheet") != std::string::npos);
}

TEST(every_help_page_is_titled_and_populated) {
  for (const HelpPage &page : help_pages()) {
    CHECK(!page.title.empty());
    CHECK(!page.sections.empty());
    for (const HelpSection &section : page.sections) {
      CHECK(!section.rows.empty());
      for (const HelpRow &row : section.rows) {
        // A row is either a table entry or prose; both need something on the
        // right, or it is a blank spacer.
        if (!row.left.empty()) {
          CHECK(!row.right.empty());
        }
      }
    }
  }
}

// The key page is generated from the key table rather than restated, so it
// cannot describe a binding that does not exist.
TEST(the_key_page_is_the_key_table) {
  const HelpPage &keys = help_pages()[0];

  size_t bindings = 0;
  for (const KeySection &section : keymap()) {
    bindings += section.bindings.size();
  }
  CHECK_EQ(keys.sections.size(), keymap().size());

  size_t rows = 0;
  for (const HelpSection &section : keys.sections) {
    rows += section.rows.size();
  }
  CHECK_EQ(rows, bindings);

  // And in the same order.
  CHECK_EQ(keys.sections[0].title, keymap()[0].title);
  CHECK_EQ(keys.sections[0].rows[0].left, keymap()[0].bindings[0].keys);
  CHECK_EQ(keys.sections[0].rows[0].right,
           keymap()[0].bindings[0].description);
}

// ------------------------------------------------------------ pagination

TEST(pagination_keeps_every_page_within_the_height) {
  for (const size_t room : {size_t{6}, size_t{10}, size_t{20}, size_t{28},
                            size_t{60}, size_t{500}}) {
    for (const HelpPage &page : paginate_help(help_pages(), room)) {
      // A single section taller than a whole page is allowed to overflow --
      // there is nothing else to do with it — but nothing else may.
      if (page.sections.size() > 1) {
        CHECK(page_height(page) <= room);
      }
    }
  }
}

TEST(pagination_loses_nothing) {
  const size_t before = total_rows(help_pages());
  for (const size_t room : {size_t{6}, size_t{15}, size_t{28}, size_t{500}}) {
    CHECK_EQ(total_rows(paginate_help(help_pages(), room)), before);
  }
}

TEST(pagination_keeps_the_order) {
  const std::vector<HelpPage> split = paginate_help(help_pages(), 12);

  std::vector<std::string> flat_before, flat_after;
  for (const HelpPage &page : help_pages()) {
    for (const HelpSection &section : page.sections) {
      flat_before.push_back(section.title);
    }
  }
  for (const HelpPage &page : split) {
    for (const HelpSection &section : page.sections) {
      flat_after.push_back(section.title);
    }
  }
  CHECK(flat_before == flat_after);
}

TEST(pagination_of_a_tall_terminal_does_not_split_at_all) {
  const std::vector<HelpPage> pages = paginate_help(help_pages(), 500);
  CHECK_EQ(pages.size(), help_pages().size());
}

TEST(pagination_survives_an_absurdly_short_terminal) {
  const std::vector<HelpPage> pages = paginate_help(help_pages(), 0);
  CHECK(!pages.empty());
  for (const HelpPage &page : pages) {
    CHECK(!page.title.empty());
    CHECK(!page.sections.empty());
  }
}

TEST(pagination_of_nothing_is_nothing) {
  CHECK(paginate_help({}, 20).empty());
}

// A continued page says so, so it is obvious that `<` goes back to the rest
// of the same subject rather than to a different one.
TEST(a_continued_page_is_named_as_one) {
  const std::vector<HelpPage> pages = paginate_help(help_pages(), 10);
  bool found = false;
  for (const HelpPage &page : pages) {
    if (page.title.find("(more)") != std::string::npos) {
      found = true;
    }
  }
  CHECK(found);
}

TEST(help_left_width_is_the_widest_entry) {
  HelpPage page;
  HelpSection section;
  section.rows = {{"ab", "x"}, {"abcdef", "y"}, {"", "prose"}};
  page.sections.push_back(section);
  CHECK_EQ(help_left_width(page), size_t{6});

  HelpPage prose;
  HelpSection only_prose;
  only_prose.rows = {{"", "nothing in the left column"}};
  prose.sections.push_back(only_prose);
  CHECK_EQ(help_left_width(prose), size_t{0});
}

// ------------------------------------------------------------ the content

// Every expression the help offers has to be one hextui can actually run.
// Shipping a cheat sheet with a broken example in it would be worse than
// shipping no cheat sheet.
TEST(every_worked_example_is_a_pattern_that_parses) {
  CHECK(!regex_examples().empty());
  for (const HelpRow &row : regex_examples()) {
    const SearchPattern pattern = parse_pattern(row.left);
    if (!pattern.valid()) {
      std::cerr << "  (example was: " << row.left << " -- " << pattern.error
                << ")\n";
    }
    CHECK(pattern.valid());
    CHECK(pattern.isRegex());
  }
}

// The syntax table is what the manual lists too, so a broken entry there
// would reach the installed documentation.
TEST(every_cheat_sheet_entry_compiles) {
  CHECK(!regex_syntax().empty());
  for (const HelpRow &row : regex_syntax()) {
    // The table uses `x` as a stand-in for "some expression"; substituting a
    // literal makes each entry a complete expression.
    std::string expression;
    for (const char c : row.left) {
      expression += (c == 'x') ? 'a' : c;
    }
    // Entries listing two spellings separated by spaces are two expressions.
    size_t begin = 0;
    while (begin < expression.size()) {
      size_t end = expression.find("  ", begin);
      if (end == std::string::npos) {
        end = expression.size();
      }
      std::string piece = expression.substr(begin, end - begin);
      while (!piece.empty() && piece.front() == ' ') {
        piece.erase(0, 1);
      }
      while (!piece.empty() && piece.back() == ' ') {
        piece.pop_back();
      }
      // `(?i)` is documented as a prefix rather than an expression, so it
      // only means anything with something after it.
      if (piece == "(?i)") {
        piece += "a";
      }
      if (!piece.empty() && piece != "NN") {
        const Regexp compiled(piece);
        if (!compiled.ok()) {
          std::cerr << "  (cheat sheet entry: " << piece << " -- "
                    << compiled.error() << ")\n";
        }
        CHECK(compiled.ok());
      }
      begin = end + 2;
    }
  }
}

// The examples are meant to be useful, not merely legal.
TEST(the_printable_run_example_finds_text_in_a_binary) {
  const SearchPattern pattern = parse_pattern("re:[ -~]{8,}");
  CHECK(pattern.valid());

  const std::string blob =
      std::string("\x01\x02\x03", 3) + "a readable string" +
      std::string("\x00\xff", 2);
  size_t begin = 0, end = 0;
  CHECK(pattern.regex->search(
      reinterpret_cast<const uint8_t *>(blob.data()), blob.size(), 0, true,
      true, begin, end));
  CHECK_EQ(blob.substr(begin, end - begin), std::string("a readable string"));
}

TEST(the_version_example_finds_a_version) {
  const SearchPattern pattern =
      parse_pattern("re:[0-9]+\\.[0-9]+\\.[0-9]+");
  CHECK(pattern.valid());

  const std::string blob = "build 1.22.333 ok";
  size_t begin = 0, end = 0;
  CHECK(pattern.regex->search(
      reinterpret_cast<const uint8_t *>(blob.data()), blob.size(), 0, true,
      true, begin, end));
  CHECK_EQ(blob.substr(begin, end - begin), std::string("1.22.333"));
}

TEST(the_magic_number_example_finds_a_png_signature) {
  const SearchPattern pattern = parse_pattern("re:\\x89PNG");
  CHECK(pattern.valid());

  const std::string blob = std::string("\x00\x89", 2) + "PNG\r\n";
  size_t begin = 0, end = 0;
  CHECK(pattern.regex->search(
      reinterpret_cast<const uint8_t *>(blob.data()), blob.size(), 0, true,
      true, begin, end));
  CHECK_EQ(begin, size_t{1});
}
