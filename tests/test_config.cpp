#include "config.h"
#include "test_harness.h"
#include "theme.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include <unistd.h>

TEST(config_defaults_when_the_document_is_empty) {
  const Config config = parse_config("");
  CHECK(config.ok());
  CHECK_EQ(config.columns, size_t{4});
  CHECK_EQ(config.words, size_t{4});
  CHECK(config.colour);
  CHECK(!config.entropy);
  CHECK(!config.minimap);
  CHECK(config.formats_dir.empty());
  CHECK(config.notes_dir.empty());
}

TEST(config_reads_the_layout) {
  const Config config = parse_config("columns: 8\nwords: 2\n");
  CHECK(config.ok());
  CHECK_EQ(config.columns, size_t{8});
  CHECK_EQ(config.words, size_t{2});
}

TEST(config_accepts_both_spellings_of_colour) {
  CHECK(!parse_config("colour: false\n").colour);
  CHECK(!parse_config("color: false\n").colour);
  CHECK(parse_config("colour: true\n").colour);
}

TEST(config_accepts_the_usual_words_for_a_boolean) {
  for (const char *yes : {"true", "yes", "on", "1", "TRUE", "Yes"}) {
    const Config config = parse_config(std::string("entropy: ") + yes + "\n");
    CHECK(config.ok());
    CHECK(config.entropy);
  }
  for (const char *no : {"false", "no", "off", "0"}) {
    const Config config = parse_config(std::string("minimap: ") + no + "\n");
    CHECK(config.ok());
    CHECK(!config.minimap);
  }
}

TEST(config_reads_the_inspector_settings) {
  CHECK(parse_config("endian: big\n").endianness == Endianness::Big);
  CHECK(parse_config("endian: be\n").endianness == Endianness::Big);
  CHECK(parse_config("endian: little\n").endianness == Endianness::Little);

  CHECK(parse_config("base: hex\n").base == NumberBase::Hex);
  CHECK(parse_config("base: binary\n").base == NumberBase::Binary);
  CHECK(parse_config("base: oct\n").base == NumberBase::Octal);

  CHECK(parse_config("export: python\n").export_format ==
        ExportFormat::Python);
  CHECK(parse_config("export: base64\n").export_format ==
        ExportFormat::Base64);
}

TEST(config_reads_the_directories) {
  const Config config =
      parse_config("formats: /opt/schemas\nnotes: /var/notes\n");
  CHECK(config.ok());
  CHECK_EQ(config.formats_dir, std::string("/opt/schemas"));
  CHECK_EQ(config.notes_dir, std::string("/var/notes"));
}

// The manual's own example writes `~/schemas`, so it had better work.
TEST(config_expands_a_leading_tilde_in_a_path) {
  const char *home = std::getenv("HOME");
  if (home == nullptr || *home == '\0') {
    return;
  }
  const Config config = parse_config("formats: ~/schemas\nnotes: ~/n\n");
  CHECK_EQ(config.formats_dir, std::string(home) + "/schemas");
  CHECK_EQ(config.notes_dir, std::string(home) + "/n");

  // Only a leading `~/`, and no other shell expansion: a config file is not
  // a shell, and quietly resolving $HOME would be a surprise.
  CHECK_EQ(parse_config("formats: /a/~/b\n").formats_dir,
           std::string("/a/~/b"));
  CHECK_EQ(parse_config("formats: ~other/x\n").formats_dir,
           std::string("~other/x"));
  CHECK_EQ(parse_config("formats: $HOME/x\n").formats_dir,
           std::string("$HOME/x"));
}

TEST(config_reads_a_theme) {
  const Config config = parse_config(
      "theme:\n"
      "  zero: white\n"
      "  printable: '#ff8800'\n"
      "  match: BlueLight\n");
  CHECK(config.ok());
  CHECK_EQ(config.theme.zero, std::string("white"));
  CHECK_EQ(config.theme.printable, std::string("#ff8800"));
  CHECK_EQ(config.theme.match, std::string("BlueLight"));
  // Untouched entries keep the shipped scheme.
  CHECK_EQ(config.theme.control, std::string("magenta"));
}

// A setting that is silently ignored is the most annoying way for a config
// file to behave, so every one of these produces a line.
TEST(config_reports_a_misspelt_key) {
  const Config config = parse_config("collumns: 8\n");
  CHECK(!config.ok());
  CHECK_EQ(config.warnings.size(), size_t{1});
  CHECK(config.warnings[0].find("collumns") != std::string::npos);
  CHECK(config.warnings[0].find("unknown") != std::string::npos);
  // And the default survives.
  CHECK_EQ(config.columns, size_t{4});
}

TEST(config_reports_a_misspelt_theme_key) {
  const Config config = parse_config("theme:\n  printible: red\n");
  CHECK(!config.ok());
  CHECK(config.warnings[0].find("theme.printible") != std::string::npos);
}

TEST(config_reports_a_value_it_cannot_use) {
  const Config bad_number = parse_config("columns: many\n");
  CHECK(!bad_number.ok());
  CHECK_EQ(bad_number.columns, size_t{4});

  const Config bad_bool = parse_config("entropy: maybe\n");
  CHECK(!bad_bool.ok());
  CHECK(!bad_bool.entropy);

  const Config bad_endian = parse_config("endian: sideways\n");
  CHECK(!bad_endian.ok());
  CHECK(bad_endian.endianness == Endianness::Little);

  const Config bad_base = parse_config("base: roman\n");
  CHECK(!bad_base.ok());

  const Config bad_export = parse_config("export: rust\n");
  CHECK(!bad_export.ok());
}

TEST(config_reports_a_colour_it_does_not_know) {
  const Config config = parse_config("theme:\n  zero: chartreuse\n");
  CHECK(!config.ok());
  CHECK(config.warnings[0].find("chartreuse") != std::string::npos);
  CHECK_EQ(config.theme.zero, std::string("graydark")); // Default kept.
}

TEST(config_rejects_a_number_out_of_range) {
  CHECK(!parse_config("columns: 0\n").ok());
  CHECK(!parse_config("columns: 999\n").ok());
  CHECK(!parse_config("words: 0\n").ok());
  CHECK(!parse_config("words: 99\n").ok());
}

// A file that will not parse at all comes back as the defaults plus a reason,
// rather than as a crash or as silence.
TEST(config_survives_a_document_it_cannot_parse) {
  const Config config = parse_config("a:\n\tb: 1\n"); // Tabs are rejected.
  CHECK(!config.ok());
  CHECK_EQ(config.columns, size_t{4});
}

TEST(config_collects_every_complaint_not_just_the_first) {
  const Config config = parse_config("columns: nope\nendian: sideways\n");
  CHECK_EQ(config.warnings.size(), size_t{2});
}

TEST(config_ignores_comments_and_blank_lines) {
  const Config config = parse_config(
      "# how wide\n"
      "\n"
      "columns: 16   # a whole line at a time\n");
  CHECK(config.ok());
  CHECK_EQ(config.columns, size_t{16});
}

TEST(loading_a_missing_config_is_not_an_error) {
  Config config;
  CHECK(!load_config_file("/nonexistent/hextui/config.yaml", config));
  CHECK(!load_config_file("", config));
  CHECK(config.ok());
  CHECK_EQ(config.columns, size_t{4});
}

TEST(config_file_round_trips_through_the_filesystem) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() /
      ("hextui_config_" + std::to_string(::getpid()) + ".yaml");
  {
    std::ofstream out(path);
    out << "columns: 8\ntheme:\n  zero: white\n";
  }

  Config config;
  CHECK(load_config_file(path.string(), config));
  CHECK(config.ok());
  CHECK_EQ(config.columns, size_t{8});
  CHECK_EQ(config.theme.zero, std::string("white"));

  std::filesystem::remove(path);
}

TEST(config_path_honours_the_override) {
  const char *saved = std::getenv("HEXTUI_CONFIG");
  ::setenv("HEXTUI_CONFIG", "/tmp/somewhere/else.yaml", 1);
  CHECK_EQ(config_path(), std::string("/tmp/somewhere/else.yaml"));
  if (saved != nullptr) {
    ::setenv("HEXTUI_CONFIG", saved, 1);
  } else {
    ::unsetenv("HEXTUI_CONFIG");
  }
}

// ------------------------------------------------------------------- theme

TEST(theme_parses_every_name_it_advertises) {
  for (const std::string &name : theme_colour_names()) {
    ftxui::Color colour;
    CHECK(parse_colour(name, colour));
    // And case does not matter.
    std::string upper = name;
    for (char &c : upper) {
      c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    CHECK(parse_colour(upper, colour));
  }
}

TEST(theme_parses_rgb) {
  ftxui::Color colour;
  CHECK(parse_colour("#ff8800", colour));
  CHECK(parse_colour("#000000", colour));
  CHECK(parse_colour("#FFFFFF", colour));
  CHECK(!parse_colour("#fff", colour));
  CHECK(!parse_colour("#gggggg", colour));
  CHECK(!parse_colour("#ff88000", colour));
}

TEST(theme_rejects_what_it_does_not_know) {
  ftxui::Color colour;
  CHECK(!parse_colour("", colour));
  CHECK(!parse_colour("chartreuse", colour));
  CHECK(!parse_colour("light blue", colour));
}

TEST(colour_or_falls_back_without_complaining) {
  CHECK(colour_or("chartreuse", ftxui::Color::Red) == ftxui::Color::Red);
  CHECK(colour_or("blue", ftxui::Color::Red) == ftxui::Color::Blue);
}

// Every default in the shipped Theme has to be a name the parser accepts, or
// hextui would start up drawing its fallbacks.
TEST(the_shipped_theme_is_entirely_parseable) {
  const Theme theme;
  ftxui::Color colour;
  for (const std::string &name :
       {theme.zero, theme.whitespace, theme.printable, theme.control,
        theme.high, theme.note, theme.diff, theme.selection, theme.match,
        theme.entropy_high, theme.entropy_mid, theme.entropy_low,
        theme.entropy_flat}) {
    CHECK(parse_colour(name, colour));
  }
}
