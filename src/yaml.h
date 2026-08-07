#pragma once

#include <string>
#include <utility>
#include <vector>

// A deliberately small YAML reader: enough for Kaitai .ksy files, and no more.
//
// hextui has no runtime dependencies and pulling in libyaml to read a schema
// would cost more than it returns. What .ksy actually uses is a narrow slice of
// YAML — nested block maps and sequences, quoted and plain scalars, flow
// sequences for magic bytes, and block scalars for documentation — so that
// slice is what this reads.
//
// Not supported, and reported as an error rather than silently misread:
// anchors, aliases, tags, multiple documents, and complex keys.
struct YamlNode {
  enum class Kind { Scalar, Map, Sequence };

  Kind kind = Kind::Scalar;
  std::string scalar;

  // The key this node was stored under, when it is an entry of a map.
  std::string key;

  // Map entries, in the order the file gave them: a .ksy `seq:` is meaningful
  // in order, and keeping it makes the structure pane match the schema.
  //
  // A vector of nodes rather than of (string, node) pairs, because the pair
  // would have to be instantiated over YamlNode while YamlNode is still
  // incomplete. The standard guarantees `std::vector` works with an incomplete
  // element type; it makes no such promise for `std::pair`, and clang rejects
  // it outright even though GCC accepts it.
  std::vector<YamlNode> entries;
  std::vector<YamlNode> sequence;

  bool isScalar() const { return kind == Kind::Scalar; }
  bool isMap() const { return kind == Kind::Map; }
  bool isSequence() const { return kind == Kind::Sequence; }

  // Value stored under `name`, or nullptr. Only meaningful on a map.
  const YamlNode *find(const std::string &name) const;

  // The scalar at `name`, or `fallback` when absent or not a scalar.
  std::string text(const std::string &name,
                   const std::string &fallback = "") const;
};

// Parses `text`. Returns false with a human-readable reason in `error`.
bool parse_yaml(const std::string &text, YamlNode &out, std::string &error);
