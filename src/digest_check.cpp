#include "digest_check.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <sstream>

namespace {

std::string lower(const std::string &text) {
  std::string out = text;
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return out;
}

bool is_hex(unsigned char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
         (c >= 'A' && c <= 'F');
}

std::string trim(const std::string &text) {
  size_t begin = 0, end = text.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) {
    ++begin;
  }
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(text[end - 1]))) {
    --end;
  }
  return text.substr(begin, end - begin);
}

} // namespace

const char *digest_algorithm_name(DigestAlgorithm algorithm) {
  switch (algorithm) {
  case DigestAlgorithm::Crc32: return "crc32";
  case DigestAlgorithm::Md5: return "md5";
  case DigestAlgorithm::Sha1: return "sha1";
  case DigestAlgorithm::Sha256: return "sha256";
  }
  return "sha256";
}

bool parse_digest_algorithm(const std::string &name, DigestAlgorithm &out) {
  std::string value = lower(trim(name));
  // Accept the hyphenated spellings people copy from release pages.
  value.erase(std::remove(value.begin(), value.end(), '-'), value.end());

  if (value == "crc32" || value == "crc") {
    out = DigestAlgorithm::Crc32;
    return true;
  }
  if (value == "md5") {
    out = DigestAlgorithm::Md5;
    return true;
  }
  if (value == "sha1") {
    out = DigestAlgorithm::Sha1;
    return true;
  }
  if (value == "sha256" || value == "sha2256") {
    out = DigestAlgorithm::Sha256;
    return true;
  }
  return false;
}

bool digest_algorithm_for_length(size_t hex_chars, DigestAlgorithm &out) {
  switch (hex_chars) {
  case 8:
    out = DigestAlgorithm::Crc32;
    return true;
  case 32:
    out = DigestAlgorithm::Md5;
    return true;
  case 40:
    out = DigestAlgorithm::Sha1;
    return true;
  case 64:
    out = DigestAlgorithm::Sha256;
    return true;
  default:
    return false;
  }
}

std::string normalise_digest(const std::string &text) {
  std::string out;

  // A pasted digest arrives either labelled ("SHA256: ab cd ef") or
  // colon-separated the way fingerprints are printed ("ab:cd:ef:01"). Both
  // use colons, so what distinguishes them is whether the part before the
  // first one could itself be hex: "sha256" cannot, "ab" can.
  std::string body = text;
  const size_t colon = text.find(':');
  if (colon != std::string::npos) {
    bool label = false;
    for (size_t i = 0; i < colon; ++i) {
      const unsigned char c = static_cast<unsigned char>(text[i]);
      if (!std::isspace(c) && !is_hex(c)) {
        label = true;
        break;
      }
    }
    if (label) {
      body = text.substr(colon + 1);
    }
  }

  for (const char c : body) {
    if (std::isspace(static_cast<unsigned char>(c)) || c == ':' || c == '-') {
      continue;
    }
    if (!is_hex(static_cast<unsigned char>(c))) {
      return ""; // Anything else means this is not a digest at all.
    }
    out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return out;
}

std::string digest_from(const Digests &digests, DigestAlgorithm algorithm) {
  switch (algorithm) {
  case DigestAlgorithm::Crc32: return digests.crc32;
  case DigestAlgorithm::Md5: return digests.md5;
  case DigestAlgorithm::Sha1: return digests.sha1;
  case DigestAlgorithm::Sha256: return digests.sha256;
  }
  return digests.sha256;
}

std::vector<ManifestEntry> parse_manifest(const std::string &text) {
  std::vector<ManifestEntry> entries;

  std::istringstream stream(text);
  std::string line;
  while (std::getline(stream, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back(); // Manifests travel between systems.
    }
    const std::string trimmed = trim(line);
    if (trimmed.empty() || trimmed[0] == '#') {
      continue;
    }

    // The digest runs to the first space.
    const size_t space = trimmed.find_first_of(" \t");
    if (space == std::string::npos) {
      continue;
    }
    const std::string digest = normalise_digest(trimmed.substr(0, space));
    DigestAlgorithm ignored = DigestAlgorithm::Sha256;
    if (digest.empty() || !digest_algorithm_for_length(digest.size(), ignored)) {
      continue; // Not a line of a checksum manifest.
    }

    std::string rest = trimmed.substr(space);
    size_t begin = 0;
    while (begin < rest.size() &&
           std::isspace(static_cast<unsigned char>(rest[begin]))) {
      ++begin;
    }
    if (begin >= rest.size()) {
      continue;
    }

    ManifestEntry entry;
    entry.digest = digest;
    // `*` marks binary mode; `?` marks a line the tool could not read in
    // text mode. Neither is part of the name.
    if (rest[begin] == '*' || rest[begin] == '?') {
      entry.binary = rest[begin] == '*';
      ++begin;
    }
    entry.name = rest.substr(begin);
    if (entry.name.empty()) {
      continue;
    }
    entries.push_back(std::move(entry));
  }
  return entries;
}

const ManifestEntry *manifest_entry_for(
    const std::vector<ManifestEntry> &entries, const std::string &path) {
  if (entries.empty() || path.empty()) {
    return nullptr;
  }

  // The name as given wins, so a manifest listing `dist/thing.bin` matches
  // when that is what was opened.
  for (const ManifestEntry &entry : entries) {
    if (entry.name == path) {
      return &entry;
    }
  }

  const std::string base = std::filesystem::path(path).filename().string();
  if (base.empty()) {
    return nullptr;
  }

  const ManifestEntry *found = nullptr;
  for (const ManifestEntry &entry : entries) {
    if (std::filesystem::path(entry.name).filename().string() == base) {
      // Two entries with the same basename cannot be told apart, and
      // guessing which was meant is exactly the wrong thing to do here.
      if (found != nullptr) {
        return nullptr;
      }
      found = &entry;
    }
  }
  return found;
}

DigestCheck compare_digest(DigestAlgorithm algorithm,
                           const std::string &expected,
                           const std::string &actual,
                           const std::string &source) {
  DigestCheck check;
  check.algorithm = algorithm;
  check.source = source;
  check.actual = normalise_digest(actual);
  check.expected = normalise_digest(expected);

  if (check.expected.empty()) {
    check.error = "that is not a digest";
    return check;
  }
  if (check.actual.empty()) {
    check.error = "nothing to compare against";
    return check;
  }
  if (check.expected.size() != check.actual.size()) {
    check.error = "expected a " + std::to_string(check.actual.size()) +
                  "-character " + digest_algorithm_name(algorithm) +
                  " digest, got " + std::to_string(check.expected.size()) +
                  " characters";
    return check;
  }

  check.ran = true;
  check.matched = check.expected == check.actual;
  return check;
}

std::string digest_check_summary(const DigestCheck &check) {
  if (!check.ran) {
    return check.error.empty() ? "could not check" : check.error;
  }

  const std::string where = check.source.empty() ? "" : " (" + check.source + ")";
  if (check.matched) {
    return std::string("MATCH: ") + digest_algorithm_name(check.algorithm) +
           " agrees" + where;
  }
  // Blunt on purpose. This is the one message in hextui that must not be
  // mistakable for good news at a glance.
  return std::string("MISMATCH: ") + digest_algorithm_name(check.algorithm) +
         " is " + check.actual + ", expected " + check.expected + where;
}
