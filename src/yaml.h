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

  // Ordered, because a .ksy `seq:` is meaningful in order and round-tripping
  // the file's own order makes the structure pane match the schema.
  std::vector<std::pair<std::string, YamlNode>> map;
  std::vector<YamlNode> sequence;

  bool isScalar() const { return kind == Kind::Scalar; }
  bool isMap() const { return kind == Kind::Map; }
  bool isSequence() const { return kind == Kind::Sequence; }

  // Value for `key`, or nullptr. Only meaningful on a map.
  const YamlNode *find(const std::string &key) const;

  // The scalar at `key`, or `fallback` when absent or not a scalar.
  std::string text(const std::string &key,
                   const std::string &fallback = "") const;
};

// Parses `text`. Returns false with a human-readable reason in `error`.
bool parse_yaml(const std::string &text, YamlNode &out, std::string &error);
