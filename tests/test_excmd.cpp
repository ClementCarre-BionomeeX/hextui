#include "excmd.h"
#include "test_harness.h"

#include <string>

TEST(a_bare_number_is_a_jump) {
  ExCommand c = parse_ex("120");
  CHECK(c.kind == ExKind::Goto);
  CHECK_EQ(c.offset, size_t{120});

  c = parse_ex("0");
  CHECK(c.kind == ExKind::Goto);
  CHECK_EQ(c.offset, size_t{0});
}

TEST(hex_offsets_are_accepted_in_both_spellings) {
  ExCommand c = parse_ex("0x1f4");
  CHECK(c.kind == ExKind::Goto);
  CHECK_EQ(c.offset, size_t{500});

  c = parse_ex("0X1F4");
  CHECK(c.kind == ExKind::Goto);
  CHECK_EQ(c.offset, size_t{500});

  c = parse_ex("1f4h");
  CHECK(c.kind == ExKind::Goto);
  CHECK_EQ(c.offset, size_t{500});
}

TEST(dollar_goes_to_the_end) {
  CHECK(parse_ex("$").kind == ExKind::GotoEnd);
  CHECK(parse_ex("  $  ").kind == ExKind::GotoEnd);
}

TEST(quit_and_help_have_short_forms) {
  CHECK(parse_ex("q").kind == ExKind::Quit);
  CHECK(parse_ex("quit").kind == ExKind::Quit);
  CHECK(parse_ex("h").kind == ExKind::Help);
  CHECK(parse_ex("help").kind == ExKind::Help);
}

TEST(write_takes_a_path) {
  ExCommand c = parse_ex("w out.bin");
  CHECK(c.kind == ExKind::Write);
  CHECK_EQ(c.argument, std::string("out.bin"));

  c = parse_ex("write  /tmp/carved.png ");
  CHECK(c.kind == ExKind::Write);
  CHECK_EQ(c.argument, std::string("/tmp/carved.png"));

  CHECK(parse_ex("w").kind == ExKind::Error);
}

TEST(copy_takes_an_optional_format) {
  ExCommand c = parse_ex("copy");
  CHECK(c.kind == ExKind::Copy);
  CHECK(c.argument.empty());

  c = parse_ex("copy python");
  CHECK(c.kind == ExKind::Copy);
  CHECK_EQ(c.argument, std::string("python"));
}

TEST(set_splits_option_and_value) {
  ExCommand c = parse_ex("set columns=8");
  CHECK(c.kind == ExKind::Set);
  CHECK_EQ(c.name, std::string("columns"));
  CHECK_EQ(c.value, std::string("8"));

  c = parse_ex("set  words = 4 ");
  CHECK(c.kind == ExKind::Set);
  CHECK_EQ(c.name, std::string("words"));
  CHECK_EQ(c.value, std::string("4"));
}

TEST(malformed_input_is_an_error_with_a_message) {
  for (const char *bad : {"", "   ", "set", "set columns", "w", "nonsense",
                          "0xzz", "12abc"}) {
    ExCommand c = parse_ex(bad);
    CHECK(c.kind == ExKind::Error);
    CHECK(!c.error.empty());
  }
}

// "12abc" must not silently parse as 12 -- a partial parse would jump
// somewhere the user did not ask for.
TEST(partial_numbers_do_not_parse_as_jumps) {
  CHECK(parse_ex("12abc").kind == ExKind::Error);
  CHECK(parse_ex("0x1f4zz").kind == ExKind::Error);
}
