#include "ksy.h"
#include "test_harness.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace {

BlockReader reader_over(const std::vector<uint8_t> &data) {
  return [&data](size_t offset, uint8_t *dst, size_t n) -> size_t {
    if (offset >= data.size()) {
      return 0;
    }
    const size_t want = std::min(n, data.size() - offset);
    std::memcpy(dst, data.data() + offset, want);
    return want;
  };
}

Structure run(const std::string &schema, const std::vector<uint8_t> &data,
              std::string *load_error = nullptr) {
  KsySpec spec;
  std::string error;
  if (!load_ksy(schema, spec, error)) {
    if (load_error != nullptr) {
      *load_error = error;
    }
    return Structure{};
  }
  return apply_ksy(spec, reader_over(data), data.size());
}

const Field *find_field(const Structure &s, const std::string &name) {
  for (const Field &field : s.fields) {
    if (field.name == name) {
      return &field;
    }
  }
  return nullptr;
}

std::vector<uint8_t> bytes_of(const std::string &text) {
  return std::vector<uint8_t>(text.begin(), text.end());
}

} // namespace

TEST(ksy_reads_the_fixed_width_types) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "  endian: le\n"
      "seq:\n"
      "  - id: a\n"
      "    type: u1\n"
      "  - id: b\n"
      "    type: u2\n"
      "  - id: c\n"
      "    type: u4\n"
      "  - id: d\n"
      "    type: s1\n";

  // 0x01, 0x0302, 0x07060504, then -1.
  const std::vector<uint8_t> data = {0x01, 0x02, 0x03, 0x04,
                                     0x05, 0x06, 0x07, 0xFF};
  const Structure s = run(schema, data);

  CHECK_EQ(s.format, std::string("sample"));
  CHECK_EQ(find_field(s, "a")->value, std::string("1"));
  CHECK_EQ(find_field(s, "b")->value, std::string("770"));        // 0x0302
  CHECK_EQ(find_field(s, "c")->value, std::string("117835012"));  // 0x07060504
  CHECK_EQ(find_field(s, "d")->value, std::string("-1"));

  CHECK_EQ(find_field(s, "b")->offset, size_t{1});
  CHECK_EQ(find_field(s, "c")->offset, size_t{3});
}

TEST(ksy_honours_endianness) {
  const std::string big =
      "meta:\n"
      "  id: sample\n"
      "  endian: be\n"
      "seq:\n"
      "  - id: value\n"
      "    type: u4\n";

  const std::vector<uint8_t> data = {0x00, 0x00, 0x01, 0x00};
  CHECK_EQ(find_field(run(big, data), "value")->value, std::string("256"));

  // A per-field suffix overrides the file's default.
  const std::string mixed =
      "meta:\n"
      "  id: sample\n"
      "  endian: be\n"
      "seq:\n"
      "  - id: value\n"
      "    type: u4le\n";
  CHECK_EQ(find_field(run(mixed, data), "value")->value,
           std::string("65536"));
}

TEST(ksy_checks_contents_and_says_when_they_do_not_match) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "seq:\n"
      "  - id: magic\n"
      "    contents: [0x89, 'PNG']\n";

  // The Structure has to outlive the pointer into it.
  const std::vector<uint8_t> good = {0x89, 'P', 'N', 'G'};
  const Structure ok = run(schema, good);
  const Field *matched = find_field(ok, "magic");
  CHECK(matched != nullptr);
  CHECK_EQ(matched->length, size_t{4});
  CHECK(matched->value.find("matches") != std::string::npos);
  CHECK(matched->value.find("DOES NOT") == std::string::npos);

  const std::vector<uint8_t> bad = {0x89, 'P', 'N', 'X'};
  const Structure wrong = run(schema, bad);
  const Field *mismatched = find_field(wrong, "magic");
  CHECK(mismatched != nullptr);
  CHECK(mismatched->value.find("DOES NOT match") != std::string::npos);
}

// A size that names an earlier field is the whole point of a schema over a
// signature: it is how a parser follows a format rather than recognising one.
TEST(ksy_resolves_a_size_from_an_earlier_field) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "  endian: le\n"
      "seq:\n"
      "  - id: len_body\n"
      "    type: u1\n"
      "  - id: body\n"
      "    size: len_body\n"
      "  - id: trailer\n"
      "    type: u1\n";

  const std::vector<uint8_t> data = {0x03, 'a', 'b', 'c', 0xFF};
  const Structure s = run(schema, data);

  const Field *body = find_field(s, "body");
  CHECK(body != nullptr);
  CHECK_EQ(body->offset, size_t{1});
  CHECK_EQ(body->length, size_t{3});

  const Field *trailer = find_field(s, "trailer");
  CHECK(trailer != nullptr);
  CHECK_EQ(trailer->offset, size_t{4});
  CHECK_EQ(trailer->value, std::string("255"));
}

TEST(ksy_evaluates_arithmetic_in_a_size) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "seq:\n"
      "  - id: n\n"
      "    type: u1\n"
      "  - id: body\n"
      "    size: n * 2 + 1\n";

  const std::vector<uint8_t> data = {0x02, 1, 2, 3, 4, 5};
  const Structure s = run(schema, data);
  const Field *body = find_field(s, "body");
  CHECK(body != nullptr);
  CHECK_EQ(body->length, size_t{5});
}

TEST(ksy_applies_conditionals) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "seq:\n"
      "  - id: version\n"
      "    type: u1\n"
      "  - id: extra\n"
      "    type: u1\n"
      "    if: version > 1\n";

  const std::vector<uint8_t> present = {0x02, 0x41};
  CHECK(find_field(run(schema, present), "extra") != nullptr);

  const std::vector<uint8_t> absent = {0x01, 0x41};
  CHECK(find_field(run(schema, absent), "extra") == nullptr);
}

TEST(ksy_repeats_a_field) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "seq:\n"
      "  - id: count\n"
      "    type: u1\n"
      "  - id: item\n"
      "    type: u1\n"
      "    repeat: expr\n"
      "    repeat-expr: count\n";

  const std::vector<uint8_t> data = {0x03, 10, 20, 30};
  const Structure s = run(schema, data);

  CHECK(find_field(s, "item[0]") != nullptr);
  CHECK_EQ(find_field(s, "item[2]")->value, std::string("30"));
  CHECK(find_field(s, "item[3]") == nullptr);
}

TEST(ksy_repeats_to_the_end_of_the_file) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "seq:\n"
      "  - id: byte\n"
      "    type: u1\n"
      "    repeat: eos\n";

  const std::vector<uint8_t> data = {1, 2, 3, 4};
  const Structure s = run(schema, data);
  CHECK_EQ(s.fields.size(), size_t{4});
  CHECK(find_field(s, "byte[3]") != nullptr);
}

TEST(ksy_recurses_into_user_types) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "  endian: le\n"
      "seq:\n"
      "  - id: header\n"
      "    type: header_type\n"
      "  - id: tail\n"
      "    type: u1\n"
      "types:\n"
      "  header_type:\n"
      "    seq:\n"
      "      - id: width\n"
      "        type: u2\n"
      "      - id: height\n"
      "        type: u2\n";

  const std::vector<uint8_t> data = {0x04, 0x00, 0x03, 0x00, 0xFF};
  const Structure s = run(schema, data);

  const Field *header = find_field(s, "header");
  CHECK(header != nullptr);
  CHECK_EQ(header->depth, 0);
  // The parent spans exactly what its children consumed.
  CHECK_EQ(header->length, size_t{4});

  const Field *width = find_field(s, "width");
  CHECK(width != nullptr);
  CHECK_EQ(width->depth, 1);
  CHECK_EQ(width->value, std::string("4"));
  CHECK_EQ(find_field(s, "height")->value, std::string("3"));
  CHECK_EQ(find_field(s, "tail")->offset, size_t{4});

  // The field path composes, exactly as it does for the built-in parsers.
  CHECK(field_path(s, 0).find("header") != std::string::npos);
  CHECK(field_path(s, 0).find("width") != std::string::npos);
}

TEST(ksy_reads_strings) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "seq:\n"
      "  - id: name\n"
      "    type: strz\n"
      "  - id: fixed\n"
      "    type: str\n"
      "    size: 3\n";

  const std::vector<uint8_t> data = {'h', 'i', 0, 'a', 'b', 'c'};
  const Structure s = run(schema, data);

  const Field *name = find_field(s, "name");
  CHECK(name != nullptr);
  CHECK_EQ(name->length, size_t{3}); // Includes the terminator.
  CHECK_EQ(name->value, std::string("\"hi\""));
  CHECK_EQ(find_field(s, "fixed")->value, std::string("\"abc\""));
}

// A schema is data, and data can be wrong. None of this may crash, hang, or
// describe bytes that are not there.
TEST(ksy_refuses_to_read_past_the_end) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "seq:\n"
      "  - id: a\n"
      "    type: u4\n"
      "  - id: b\n"
      "    type: u4\n";

  const std::vector<uint8_t> data = {1, 2, 3, 4, 5}; // Only five bytes.
  const Structure s = run(schema, data);

  CHECK(!s.note.empty());
  for (const Field &field : s.fields) {
    CHECK(field.offset + field.length <= data.size());
  }
}

TEST(ksy_refuses_an_enormous_size) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "seq:\n"
      "  - id: body\n"
      "    size: 4000000000\n";

  const std::vector<uint8_t> data = {1, 2, 3, 4};
  const Structure s = run(schema, data);
  CHECK(!s.note.empty());
  for (const Field &field : s.fields) {
    CHECK(field.offset + field.length <= data.size());
  }
}

TEST(ksy_reports_the_parts_of_the_language_it_does_not_implement) {
  const std::string with_process =
      "meta:\n"
      "  id: sample\n"
      "seq:\n"
      "  - id: body\n"
      "    size: 2\n"
      "    process: zlib\n";

  const Structure s = run(with_process, {1, 2, 3, 4});
  CHECK(s.note.find("process") != std::string::npos);

  const std::string with_switch =
      "meta:\n"
      "  id: sample\n"
      "seq:\n"
      "  - id: body\n"
      "    type:\n"
      "      switch-on: kind\n"
      "      cases: {}\n";
  const Structure switched = run(with_switch, {1, 2, 3, 4});
  CHECK(switched.note.find("switch-on") != std::string::npos);
}

TEST(ksy_rejects_a_schema_without_the_required_parts) {
  KsySpec spec;
  std::string error;

  CHECK(!load_ksy("seq:\n  - id: a\n    type: u1\n", spec, error));
  CHECK(error.find("meta") != std::string::npos);

  CHECK(!load_ksy("meta:\n  id: x\n", spec, error));
  CHECK(error.find("seq") != std::string::npos);

  CHECK(!load_ksy("meta:\n  endian: le\nseq: []\n", spec, error));
  CHECK(error.find("id") != std::string::npos);
}

TEST(ksy_unknown_names_in_an_expression_are_refused) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "seq:\n"
      "  - id: body\n"
      "    size: nonexistent_field\n";

  const Structure s = run(schema, {1, 2, 3, 4});
  CHECK(!s.note.empty());
  CHECK(s.note.find("nonexistent_field") != std::string::npos);
}

TEST(ksy_matches_a_file_by_extension) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "  file-extension: smp\n"
      "seq:\n"
      "  - id: a\n"
      "    type: u1\n";

  KsySpec spec;
  std::string error;
  CHECK(load_ksy(schema, spec, error));

  std::vector<KsySpec> specs;
  specs.push_back(spec);

  CHECK(choose_ksy(specs, "thing.smp") != nullptr);
  CHECK(choose_ksy(specs, "thing.SMP") != nullptr); // Case-insensitive.
  CHECK(choose_ksy(specs, "thing.bin") == nullptr);
  CHECK(choose_ksy(specs, "noextension") == nullptr);
}

TEST(ksy_on_an_empty_file_produces_nothing) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "seq:\n"
      "  - id: a\n"
      "    type: u1\n";

  CHECK(run(schema, {}).empty());
}

TEST(ksy_truncation_at_every_point_is_survivable) {
  const std::string schema =
      "meta:\n"
      "  id: sample\n"
      "  endian: le\n"
      "seq:\n"
      "  - id: magic\n"
      "    contents: 'HEX'\n"
      "  - id: count\n"
      "    type: u2\n"
      "  - id: item\n"
      "    type: u4\n"
      "    repeat: expr\n"
      "    repeat-expr: count\n";

  std::vector<uint8_t> whole = bytes_of("HEX");
  whole.push_back(2);
  whole.push_back(0);
  for (int i = 0; i < 8; ++i) {
    whole.push_back(static_cast<uint8_t>(i));
  }

  for (size_t length = 0; length <= whole.size(); ++length) {
    const std::vector<uint8_t> prefix(whole.begin(),
                                      whole.begin() +
                                          static_cast<long>(length));
    const Structure s = run(schema, prefix);
    for (const Field &field : s.fields) {
      CHECK(field.offset + field.length <= prefix.size());
    }
  }
}
