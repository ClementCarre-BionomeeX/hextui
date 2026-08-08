#pragma once

#include "hash.h"

#include <cstddef>
#include <string>
#include <vector>

// Checking a file against a digest somebody else published.
//
// hextui could already compute a SHA-256; what it could not do was tell you
// whether it was the right one. That left the last step of the job -- the
// whole reason for the question "is this file what it claims to be" -- as a
// human comparing sixty-four hex characters by eye, which is the one thing
// people are reliably bad at.
//
// Distinct from src/verify.cpp, which checks the checksums a file declares
// *about itself*. This checks it against a claim made somewhere else: a
// release page, a SHA256SUMS manifest, an email.
enum class DigestAlgorithm { Crc32, Md5, Sha1, Sha256 };

const char *digest_algorithm_name(DigestAlgorithm algorithm);

// Accepts "sha256", "sha-256", "SHA256", "md5", "sha1", "crc32".
bool parse_digest_algorithm(const std::string &name, DigestAlgorithm &out);

// Which algorithm produces a digest of this many hex characters. Unambiguous
// for the four supported: 8, 32, 40, 64.
bool digest_algorithm_for_length(size_t hex_chars, DigestAlgorithm &out);

// Lowercases and strips whitespace, colons and a leading "sha256:" style
// prefix. Returns "" when what is left is not a run of hex digits, so a
// mistyped digest is rejected rather than silently failing to match.
std::string normalise_digest(const std::string &text);

// Picks the digest of `algorithm` out of a computed set.
std::string digest_from(const Digests &digests, DigestAlgorithm algorithm);

// One line of a checksum manifest: the format `sha256sum` and friends write.
//
//   <hex>  <name>      two spaces, text mode
//   <hex> *<name>      space then asterisk, binary mode
struct ManifestEntry {
  std::string digest; // Normalised.
  std::string name;
  bool binary = false;
};

// Never fails: lines it cannot read are skipped, as a comment or as damage.
std::vector<ManifestEntry> parse_manifest(const std::string &text);

// The entry naming `path`, matched on the full name first and then on the
// basename -- a manifest usually sits beside the files it lists, so the names
// in it are rarely the path you opened. Null when nothing matches.
const ManifestEntry *manifest_entry_for(const std::vector<ManifestEntry> &entries,
                                        const std::string &path);

// The outcome, ready to be phrased for the status bar.
struct DigestCheck {
  bool ran = false;     // False when the request itself was unusable.
  bool matched = false;
  DigestAlgorithm algorithm = DigestAlgorithm::Sha256;
  std::string expected;
  std::string actual;
  std::string source; // "SHA256SUMS", or "" when given by hand.
  std::string error;  // Why it did not run.
};

// Compares `actual` against `expected`, both already computed.
DigestCheck compare_digest(DigestAlgorithm algorithm,
                           const std::string &expected,
                           const std::string &actual,
                           const std::string &source = "");

// A sentence for the status bar. Deliberately blunt about a mismatch: this is
// the one message in hextui that must not be mistakable for good news.
std::string digest_check_summary(const DigestCheck &check);
