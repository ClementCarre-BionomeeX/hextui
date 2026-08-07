#include "cli.h"
#include "test_harness.h"

#include <string>
#include <vector>

namespace {

// Mirrors what main() receives: argv[0] is the program name.
Options parse(const std::vector<const char *> &arguments) {
  std::vector<const char *> argv;
  argv.push_back("hextui");
  for (const char *argument : arguments) {
    argv.push_back(argument);
  }
  return parse_arguments(static_cast<int>(argv.size()), argv.data());
}

} // namespace

TEST(cli_takes_a_single_file) {
  const Options options = parse({"data.bin"});

  CHECK(!options.failed);
  CHECK(options.action == Options::Action::Run);
  CHECK_EQ(options.file, std::string("data.bin"));
  CHECK(options.compare.empty());
  CHECK(options.ksy.empty());
}

TEST(cli_takes_a_second_file_to_compare) {
  const Options options = parse({"a.bin", "b.bin"});

  CHECK(!options.failed);
  CHECK_EQ(options.file, std::string("a.bin"));
  CHECK_EQ(options.compare, std::string("b.bin"));
}

TEST(cli_accepts_a_schema_in_every_spelling) {
  for (const std::vector<const char *> &arguments :
       {std::vector<const char *>{"-k", "s.ksy", "data.bin"},
        std::vector<const char *>{"--ksy", "s.ksy", "data.bin"},
        std::vector<const char *>{"--ksy=s.ksy", "data.bin"}}) {
    const Options options = parse(arguments);
    CHECK(!options.failed);
    CHECK_EQ(options.ksy, std::string("s.ksy"));
    CHECK_EQ(options.file, std::string("data.bin"));
  }
}

// The option has to work on either side of the file name, because people
// write it both ways and neither is wrong.
TEST(cli_accepts_the_schema_after_the_file) {
  const Options options = parse({"data.bin", "--ksy", "s.ksy"});

  CHECK(!options.failed);
  CHECK_EQ(options.file, std::string("data.bin"));
  CHECK_EQ(options.ksy, std::string("s.ksy"));
}

TEST(cli_combines_a_schema_with_a_comparison) {
  const Options options = parse({"-k", "s.ksy", "a.bin", "b.bin"});

  CHECK(!options.failed);
  CHECK_EQ(options.ksy, std::string("s.ksy"));
  CHECK_EQ(options.file, std::string("a.bin"));
  CHECK_EQ(options.compare, std::string("b.bin"));
}

TEST(cli_recognises_the_actions) {
  CHECK(parse({"--help"}).action == Options::Action::Help);
  CHECK(parse({"-h"}).action == Options::Action::Help);
  CHECK(parse({"--version"}).action == Options::Action::Version);
  CHECK(parse({"-V"}).action == Options::Action::Version);
  CHECK(parse({"--man"}).action == Options::Action::Man);

  // Asking for help is not a failure.
  CHECK(!parse({"--help"}).failed);

  // An action wins even with a file present, and does not become an error.
  const Options options = parse({"data.bin", "--version"});
  CHECK(options.action == Options::Action::Version);
  CHECK(!options.failed);
}

TEST(cli_with_no_arguments_shows_usage_and_fails) {
  const Options options = parse({});

  CHECK(options.action == Options::Action::Help);
  CHECK(options.failed);
  // No message: there is nothing to correct, only nothing to do.
  CHECK(options.error.empty());
}

// A lone "-" is the standard-input file, not a malformed flag.
TEST(cli_treats_a_bare_dash_as_a_file) {
  const Options options = parse({"-"});

  CHECK(!options.failed);
  CHECK(options.action == Options::Action::Run);
  CHECK_EQ(options.file, std::string("-"));
}

TEST(cli_reads_stdin_with_a_schema) {
  const Options options = parse({"-k", "s.ksy", "-"});

  CHECK(!options.failed);
  CHECK_EQ(options.file, std::string("-"));
  CHECK_EQ(options.ksy, std::string("s.ksy"));
}

TEST(cli_rejects_a_schema_option_with_no_value) {
  for (const char *flag : {"-k", "--ksy"}) {
    const Options options = parse({flag});
    CHECK(options.failed);
    CHECK(options.error.find("file name") != std::string::npos);
  }

  const Options empty = parse({"--ksy=", "data.bin"});
  CHECK(empty.failed);
}

// `-k --version` is a forgotten argument, not a schema called "--version".
TEST(cli_rejects_a_schema_option_followed_by_a_flag) {
  const Options options = parse({"-k", "--version", "data.bin"});

  CHECK(options.failed);
  CHECK(options.error.find("--version") != std::string::npos);
  // And it did not quietly become a version request.
  CHECK(options.action != Options::Action::Version);
}

TEST(cli_rejects_unknown_options) {
  const Options options = parse({"--wat", "data.bin"});

  CHECK(options.failed);
  CHECK(options.error.find("--wat") != std::string::npos);
}

TEST(cli_rejects_too_many_files) {
  const Options options = parse({"a.bin", "b.bin", "c.bin"});

  CHECK(options.failed);
  CHECK(options.error.find("at most two") != std::string::npos);
}

// After "--", a file called "--ksy" is just a file.
TEST(cli_stops_reading_options_after_a_double_dash) {
  const Options options = parse({"--", "-weird-name"});

  CHECK(!options.failed);
  CHECK_EQ(options.file, std::string("-weird-name"));
  CHECK(options.ksy.empty());
}

TEST(cli_lets_the_last_schema_win) {
  const Options options = parse({"-k", "first.ksy", "--ksy", "second.ksy",
                                 "data.bin"});

  CHECK(!options.failed);
  CHECK_EQ(options.ksy, std::string("second.ksy"));
}
