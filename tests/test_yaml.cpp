#include "test_harness.h"
#include "yaml.h"

#include <string>

namespace {

YamlNode parse(const std::string &text) {
  YamlNode node;
  std::string error;
  if (!parse_yaml(text, node, error)) {
    return YamlNode{};
  }
  return node;
}

} // namespace

TEST(yaml_reads_a_nested_map) {
  const YamlNode root = parse(
      "meta:\n"
      "  id: gif\n"
      "  endian: le\n"
      "other: 7\n");

  CHECK(root.isMap());
  const YamlNode *meta = root.find("meta");
  CHECK(meta != nullptr);
  CHECK(meta->isMap());
  CHECK_EQ(meta->text("id"), std::string("gif"));
  CHECK_EQ(meta->text("endian"), std::string("le"));
  CHECK_EQ(root.text("other"), std::string("7"));
  CHECK(root.find("missing") == nullptr);
}

TEST(yaml_reads_a_sequence_of_maps) {
  const YamlNode root = parse(
      "seq:\n"
      "  - id: magic\n"
      "    contents: GIF\n"
      "  - id: version\n"
      "    size: 3\n");

  const YamlNode *seq = root.find("seq");
  CHECK(seq != nullptr);
  CHECK(seq->isSequence());
  CHECK_EQ(seq->sequence.size(), size_t{2});

  CHECK_EQ(seq->sequence[0].text("id"), std::string("magic"));
  CHECK_EQ(seq->sequence[0].text("contents"), std::string("GIF"));
  CHECK_EQ(seq->sequence[1].text("id"), std::string("version"));
  CHECK_EQ(seq->sequence[1].text("size"), std::string("3"));
}

// The order of `seq` is the order of the file, so it has to survive.
TEST(yaml_keeps_map_order) {
  const YamlNode root = parse("a: 1\nb: 2\nc: 3\n");
  CHECK_EQ(root.entries.size(), size_t{3});
  CHECK_EQ(root.entries[0].key, std::string("a"));
  CHECK_EQ(root.entries[1].key, std::string("b"));
  CHECK_EQ(root.entries[2].key, std::string("c"));
}

TEST(yaml_reads_flow_sequences) {
  const YamlNode root = parse("contents: [0x89, 'PNG', 13, 10]\n");
  const YamlNode *contents = root.find("contents");

  CHECK(contents != nullptr);
  CHECK(contents->isSequence());
  CHECK_EQ(contents->sequence.size(), size_t{4});
  CHECK_EQ(contents->sequence[0].scalar, std::string("0x89"));
  CHECK_EQ(contents->sequence[1].scalar, std::string("PNG"));
  CHECK_EQ(contents->sequence[3].scalar, std::string("10"));
}

TEST(yaml_handles_quotes_and_escapes) {
  const YamlNode root = parse(
      "single: 'it''s here'\n"
      "double: \"a\\tb\"\n"
      "hexbyte: \"\\x41\"\n"
      "plain: no quotes here\n");

  CHECK_EQ(root.text("single"), std::string("it's here"));
  CHECK_EQ(root.text("double"), std::string("a\tb"));
  CHECK_EQ(root.text("hexbyte"), std::string("A"));
  CHECK_EQ(root.text("plain"), std::string("no quotes here"));
}

TEST(yaml_strips_comments_but_not_hashes_in_strings) {
  const YamlNode root = parse(
      "# a leading comment\n"
      "a: 1  # trailing\n"
      "b: 'has # inside'\n"
      "c: not#a#comment\n");

  CHECK_EQ(root.text("a"), std::string("1"));
  CHECK_EQ(root.text("b"), std::string("has # inside"));
  CHECK_EQ(root.text("c"), std::string("not#a#comment"));
}

TEST(yaml_reads_block_scalars) {
  const YamlNode root = parse(
      "doc: |\n"
      "  first line\n"
      "  second line\n"
      "after: 2\n");

  CHECK_EQ(root.text("doc"), std::string("first line\nsecond line"));
  // The block must not swallow what follows it.
  CHECK_EQ(root.text("after"), std::string("2"));
}

TEST(yaml_reads_deeply_nested_types) {
  const YamlNode root = parse(
      "types:\n"
      "  header:\n"
      "    seq:\n"
      "      - id: magic\n"
      "        size: 4\n"
      "  body:\n"
      "    seq:\n"
      "      - id: len\n"
      "        type: u4\n");

  const YamlNode *types = root.find("types");
  CHECK(types != nullptr);
  CHECK_EQ(types->entries.size(), size_t{2});

  const YamlNode *header = types->find("header");
  CHECK(header != nullptr);
  const YamlNode *seq = header->find("seq");
  CHECK(seq != nullptr);
  CHECK(seq->isSequence());
  CHECK_EQ(seq->sequence[0].text("id"), std::string("magic"));

  const YamlNode *body = types->find("body");
  CHECK(body != nullptr);
  CHECK_EQ(body->find("seq")->sequence[0].text("type"), std::string("u4"));
}

TEST(yaml_rejects_tabs) {
  YamlNode node;
  std::string error;
  CHECK(!parse_yaml("a:\n\tb: 1\n", node, error));
  CHECK(error.find("tab") != std::string::npos);
}

TEST(yaml_accepts_an_empty_document) {
  YamlNode node;
  std::string error;
  CHECK(parse_yaml("", node, error));
  CHECK(parse_yaml("# only a comment\n", node, error));
}
