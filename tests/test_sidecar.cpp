#include "sidecar.h"
#include "temp_file.h"
#include "test_harness.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

TEST(sidecar_round_trips_through_its_text_form) {
  Sidecar original;
  original.marks['a'] = 100;
  original.marks['z'] = 0;
  original.notes.push_back({0, 7, "PNG signature"});
  original.notes.push_back({16, 19, "width, big-endian"});

  const std::string text = format_sidecar(original, "/tmp/thing.png");
  const Sidecar parsed = parse_sidecar(text);

  CHECK_EQ(parsed.marks.size(), size_t{2});
  CHECK_EQ(parsed.marks.at('a'), size_t{100});
  CHECK_EQ(parsed.marks.at('z'), size_t{0});

  CHECK_EQ(parsed.notes.size(), size_t{2});
  CHECK_EQ(parsed.notes[0].begin, size_t{0});
  CHECK_EQ(parsed.notes[0].end, size_t{7});
  CHECK_EQ(parsed.notes[0].text, std::string("PNG signature"));
  CHECK_EQ(parsed.notes[1].text, std::string("width, big-endian"));

  // And again, so the form is stable rather than merely readable once.
  CHECK_EQ(format_sidecar(parsed, "/tmp/thing.png"), text);
}

TEST(sidecar_notes_may_contain_spaces_and_punctuation) {
  Sidecar sidecar;
  sidecar.notes.push_back({4, 8, "length: wrong? check against 0x10"});

  const Sidecar parsed =
      parse_sidecar(format_sidecar(sidecar, "file"));
  CHECK_EQ(parsed.notes.size(), size_t{1});
  CHECK_EQ(parsed.notes[0].text,
           std::string("length: wrong? check against 0x10"));
}

// The file is meant to be hand-editable, so a person will get it wrong.
TEST(sidecar_ignores_lines_it_cannot_read) {
  const Sidecar parsed = parse_sidecar(
      "# a comment\n"
      "\n"
      "mark a 10\n"
      "mark toolong 20\n"      // Not a single letter.
      "mark b notanumber\n"    // Not an offset.
      "note 5 2 backwards\n"   // End before begin.
      "note 0 3 fine\n"
      "something else\n");

  CHECK_EQ(parsed.marks.size(), size_t{1});
  CHECK_EQ(parsed.marks.at('a'), size_t{10});
  CHECK_EQ(parsed.notes.size(), size_t{1});
  CHECK_EQ(parsed.notes[0].text, std::string("fine"));
}

TEST(sidecar_sorts_notes_by_offset) {
  const Sidecar parsed = parse_sidecar(
      "note 100 110 third\n"
      "note 0 5 first\n"
      "note 50 60 second\n");

  CHECK_EQ(parsed.notes.size(), size_t{3});
  CHECK_EQ(parsed.notes[0].text, std::string("first"));
  CHECK_EQ(parsed.notes[1].text, std::string("second"));
  CHECK_EQ(parsed.notes[2].text, std::string("third"));
}

TEST(note_lookup_prefers_the_tightest_range) {
  std::vector<Note> notes = {
      {0, 100, "the whole header"},
      {16, 19, "width"},
  };

  const Note *outer = note_at(notes, 5);
  CHECK(outer != nullptr);
  CHECK_EQ(outer->text, std::string("the whole header"));

  // Inside both, the more specific one is what you want to be told.
  const Note *inner = note_at(notes, 17);
  CHECK(inner != nullptr);
  CHECK_EQ(inner->text, std::string("width"));

  CHECK(note_at(notes, 500) == nullptr);
  CHECK(note_at({}, 0) == nullptr);
}

TEST(sidecar_paths_differ_for_same_named_files_in_different_places) {
  setenv("HEXTUI_NOTES", "/tmp/hextui-test-notes", 1);

  const std::string one = sidecar_path_for("/some/dir/data.bin");
  const std::string two = sidecar_path_for("/other/dir/data.bin");

  CHECK(!one.empty());
  CHECK(one != two);
  // The name stays recognisable even though the path is hashed in.
  CHECK(one.find("data.bin") != std::string::npos);
  CHECK(two.find("data.bin") != std::string::npos);

  // And it is stable between calls.
  CHECK_EQ(sidecar_path_for("/some/dir/data.bin"), one);
  unsetenv("HEXTUI_NOTES");
}

TEST(sidecar_survives_a_save_and_load) {
  const std::filesystem::path directory =
      std::filesystem::temp_directory_path() / "hextui-sidecar-test";
  std::filesystem::remove_all(directory);

  const std::string path = (directory / "notes.notes").string();

  Sidecar sidecar;
  sidecar.marks['q'] = 42;
  sidecar.notes.push_back({8, 15, "a header"});

  std::string error;
  CHECK(save_sidecar(path, sidecar, "source.bin", error));
  CHECK(std::filesystem::exists(path));

  Sidecar loaded;
  CHECK(load_sidecar(path, loaded));
  CHECK_EQ(loaded.marks.at('q'), size_t{42});
  CHECK_EQ(loaded.notes.size(), size_t{1});
  CHECK_EQ(loaded.notes[0].text, std::string("a header"));

  // Emptying it removes the file rather than leaving a stub behind.
  CHECK(save_sidecar(path, Sidecar{}, "source.bin", error));
  CHECK(!std::filesystem::exists(path));

  std::filesystem::remove_all(directory);
}

TEST(loading_a_missing_sidecar_is_not_an_error_worth_reporting) {
  Sidecar sidecar;
  CHECK(!load_sidecar("/nonexistent/hextui/notes/nothing.notes", sidecar));
  CHECK(sidecar.empty());
  CHECK(!load_sidecar("", sidecar));
}

// Search patterns ride along in the same file. A pattern that found something
// in this binary is a finding about this binary, so it belongs beside the
// notes rather than in one global list.
TEST(sidecar_round_trips_search_history) {
  Sidecar original;
  original.searches.push_back("de ad be ef");
  original.searches.push_back("\"PNG\"");
  original.searches.push_back("4f ?? 4f");

  const std::string text = format_sidecar(original, "/tmp/thing.bin");
  const Sidecar parsed = parse_sidecar(text);

  CHECK_EQ(parsed.searches.size(), size_t{3});
  CHECK_EQ(parsed.searches[0], std::string("de ad be ef"));
  CHECK_EQ(parsed.searches[1], std::string("\"PNG\""));
  CHECK_EQ(parsed.searches[2], std::string("4f ?? 4f"));
  CHECK_EQ(format_sidecar(parsed, "/tmp/thing.bin"), text);
}

// A `#` inside a pattern is data, not the start of a comment.
TEST(sidecar_search_patterns_may_contain_a_hash) {
  Sidecar original;
  original.searches.push_back("\"tag#1\"");

  const Sidecar parsed = parse_sidecar(format_sidecar(original, "f"));
  CHECK_EQ(parsed.searches.size(), size_t{1});
  CHECK_EQ(parsed.searches[0], std::string("\"tag#1\""));
}

TEST(sidecar_caps_the_search_history) {
  Sidecar original;
  for (size_t i = 0; i < kSidecarSearchLimit + 10; ++i) {
    original.searches.push_back("pattern" + std::to_string(i));
  }

  const Sidecar parsed = parse_sidecar(format_sidecar(original, "f"));
  CHECK_EQ(parsed.searches.size(), kSidecarSearchLimit);
  // The newest survive; the oldest fall off the front.
  CHECK_EQ(parsed.searches.back(),
           "pattern" + std::to_string(kSidecarSearchLimit + 9));
}

// A sidecar holding nothing but searches is still worth writing.
TEST(sidecar_with_only_searches_is_not_empty) {
  Sidecar sidecar;
  sidecar.searches.push_back("de ad");
  CHECK(!sidecar.empty());
}

// Old sidecars have no `search` lines, and an older hextui ignores the ones
// this version writes: the 1.0.0 promise about the format cuts both ways.
TEST(sidecar_without_searches_still_loads) {
  const Sidecar parsed = parse_sidecar("mark a 7\nnote 0 7 sig\n");
  CHECK(parsed.searches.empty());
  CHECK_EQ(parsed.marks.at('a'), size_t{7});
}
