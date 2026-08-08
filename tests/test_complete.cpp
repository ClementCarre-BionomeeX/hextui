#include "complete.h"
#include "excmd.h"
#include "test_harness.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <unistd.h>

namespace {

// A directory of known contents that removes itself, so the path cases below
// are not at the mercy of whatever is in the working directory.
class TempDir {
public:
  TempDir() {
    static int counter = 0;
    path_ = std::filesystem::temp_directory_path() /
            ("hextui_complete_" + std::to_string(++counter) + "_" +
             std::to_string(::getpid()));
    std::filesystem::create_directories(path_);
  }
  ~TempDir() {
    std::error_code code;
    std::filesystem::remove_all(path_, code);
  }
  TempDir(const TempDir &) = delete;
  TempDir &operator=(const TempDir &) = delete;

  void file(const std::string &name) const {
    std::ofstream out(path_ / name);
    out << "x";
  }
  void dir(const std::string &name) const {
    std::filesystem::create_directories(path_ / name);
  }
  // With the trailing slash, which is what you would have typed.
  std::string prefix() const { return path_.string() + "/"; }

private:
  std::filesystem::path path_;
};

bool contains(const std::vector<std::string> &values, const std::string &want) {
  return std::find(values.begin(), values.end(), want) != values.end();
}

} // namespace

TEST(common_prefix_of_nothing_is_empty) {
  CHECK_EQ(common_prefix({}), std::string(""));
  CHECK_EQ(common_prefix({"alone"}), std::string("alone"));
  CHECK_EQ(common_prefix({"abc", "abd"}), std::string("ab"));
  CHECK_EQ(common_prefix({"abc", "xyz"}), std::string(""));
  // A candidate that is itself the prefix of the others.
  CHECK_EQ(common_prefix({"ab", "abc", "abd"}), std::string("ab"));
}

TEST(complete_offers_command_names) {
  const Completion result = complete_command("ve", 2);
  CHECK_EQ(result.matches.size(), size_t{1});
  CHECK_EQ(result.matches[0], std::string("verify"));
  CHECK_EQ(result.insertion, std::string("verify"));
  CHECK_EQ(result.begin, size_t{0});
  CHECK_EQ(result.end, size_t{2});
  CHECK(!result.ambiguous());
}

TEST(complete_stops_at_the_ambiguity) {
  // "h" and "help" both start with h, as does "hash".
  const Completion result = complete_command("h", 1);
  CHECK(result.ambiguous());
  CHECK(contains(result.matches, "h"));
  CHECK(contains(result.matches, "hash"));
  CHECK(contains(result.matches, "help"));
  // Nothing further is unambiguous, so nothing more gets inserted.
  CHECK_EQ(result.insertion, std::string("h"));
}

TEST(complete_of_an_empty_line_offers_every_verb) {
  const Completion result = complete_command("", 0);
  CHECK_EQ(result.matches.size(), ex_verbs().size());
}

TEST(complete_of_an_unknown_verb_offers_nothing) {
  const Completion result = complete_command("zz", 2);
  CHECK(result.empty());
}

// Only the three commands that take a path get file completion; offering the
// filesystem after `:set` would be noise.
TEST(complete_does_not_offer_files_to_commands_without_paths) {
  TempDir dir;
  dir.file("target.bin");

  CHECK(complete_command("set " + dir.prefix(), 4 + dir.prefix().size())
            .empty());
  CHECK(complete_command("hash " + dir.prefix(), 5 + dir.prefix().size())
            .empty());
}

TEST(complete_offers_files_after_a_path_command) {
  TempDir dir;
  dir.file("target.bin");
  dir.file("other.txt");

  for (const std::string verb : {"w ", "diff ", "ksy "}) {
    const std::string line = verb + dir.prefix() + "tar";
    const Completion result = complete_command(line, line.size());
    CHECK_EQ(result.matches.size(), size_t{1});
    CHECK_EQ(result.matches[0], dir.prefix() + "target.bin");
    // The completion replaces only the path word, not the verb.
    CHECK_EQ(result.begin, verb.size());
    CHECK_EQ(result.end, line.size());
  }
}

TEST(complete_marks_directories_with_a_slash) {
  TempDir dir;
  dir.dir("subdir");
  dir.file("subfile");

  const std::vector<std::string> matches = complete_path(dir.prefix() + "sub");
  CHECK_EQ(matches.size(), size_t{2});
  CHECK(contains(matches, dir.prefix() + "subdir/"));
  CHECK(contains(matches, dir.prefix() + "subfile"));
}

TEST(complete_path_hides_dotfiles_until_the_dot_is_typed) {
  TempDir dir;
  dir.file(".hidden");
  dir.file("shown");

  const std::vector<std::string> all = complete_path(dir.prefix());
  CHECK_EQ(all.size(), size_t{1});
  CHECK_EQ(all[0], dir.prefix() + "shown");

  const std::vector<std::string> dotted = complete_path(dir.prefix() + ".");
  CHECK_EQ(dotted.size(), size_t{1});
  CHECK_EQ(dotted[0], dir.prefix() + ".hidden");
}

TEST(complete_path_of_a_missing_directory_yields_nothing) {
  CHECK(complete_path("/no/such/directory/anywhere/x").empty());
}

TEST(complete_path_returns_sorted_matches) {
  TempDir dir;
  dir.file("c.bin");
  dir.file("a.bin");
  dir.file("b.bin");

  const std::vector<std::string> matches = complete_path(dir.prefix());
  CHECK_EQ(matches.size(), size_t{3});
  CHECK(std::is_sorted(matches.begin(), matches.end()));
}

// Accepting a completion must give back something the user could have typed:
// expanding ~ into an absolute path behind their back would be a surprise.
TEST(complete_path_keeps_the_tilde_it_was_given) {
  const char *home = std::getenv("HOME");
  if (home == nullptr || *home == '\0') {
    return; // Nothing to expand against.
  }

  const std::vector<std::string> matches = complete_path("~/");
  for (const std::string &match : matches) {
    CHECK(!match.empty() && match[0] == '~');
  }

  // A bare ~ means the home directory's contents, not its siblings.
  const std::vector<std::string> bare = complete_path("~");
  CHECK_EQ(bare.size(), matches.size());
}

// The table that feeds completion is a second copy of the names `parse_ex`
// matches on. If one drifts, this fails.
TEST(every_completion_verb_is_a_real_command) {
  for (const ExVerb &verb : ex_verbs()) {
    const ExCommand parsed = parse_ex(verb.name);
    // Some verbs need an argument and report that; what none of them may do is
    // come back as an unknown command.
    const bool unknown =
        parsed.kind == ExKind::Error &&
        parsed.error.find("unknown command") != std::string::npos;
    if (unknown) {
      std::cerr << "  (verb was: " << verb.name << ")\n";
    }
    CHECK(!unknown);
  }
}

// Exactly the commands whose argument is a file name. `:diff` is in the list
// even though it is also valid bare, where it closes the comparison.
TEST(the_path_verbs_are_the_ones_that_name_a_file) {
  std::vector<std::string> paths;
  for (const ExVerb &verb : ex_verbs()) {
    if (verb.takes_path) {
      paths.push_back(verb.name);
    }
  }
  std::sort(paths.begin(), paths.end());

  // `verify` is in the list because `:verify sums <file>` names one, even
  // though its first argument is a digest rather than a path.
  const std::vector<std::string> expected = {"diff", "export",   "ksy",
                                             "snapshot", "verify", "w",
                                             "write"};
  CHECK_EQ(paths.size(), expected.size());
  CHECK(paths == expected);
}

TEST(the_verb_table_is_sorted_and_free_of_duplicates) {
  std::vector<std::string> names;
  for (const ExVerb &verb : ex_verbs()) {
    names.push_back(verb.name);
  }
  CHECK(std::is_sorted(names.begin(), names.end()));
  CHECK(std::adjacent_find(names.begin(), names.end()) == names.end());
}
