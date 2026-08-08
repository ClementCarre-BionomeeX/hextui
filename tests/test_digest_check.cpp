#include "digest_check.h"
#include "hash.h"
#include "temp_file.h"
#include "test_harness.h"

#include <string>
#include <vector>

namespace {

// The published SHA-256 of the empty string, and of "abc".
const char *kEmptySha256 =
    "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
const char *kAbcSha256 =
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";

BlockReader reader_for(const std::string &data) {
  return [&data](size_t offset, uint8_t *dst, size_t n) -> size_t {
    if (offset >= data.size()) {
      return 0;
    }
    const size_t got = std::min(n, data.size() - offset);
    std::copy(data.begin() + static_cast<long>(offset),
              data.begin() + static_cast<long>(offset + got), dst);
    return got;
  };
}

} // namespace

TEST(digest_algorithms_are_named_and_parsed) {
  DigestAlgorithm algorithm = DigestAlgorithm::Crc32;
  CHECK(parse_digest_algorithm("sha256", algorithm));
  CHECK(algorithm == DigestAlgorithm::Sha256);
  // The spellings people copy off a release page.
  CHECK(parse_digest_algorithm("SHA-256", algorithm));
  CHECK(algorithm == DigestAlgorithm::Sha256);
  CHECK(parse_digest_algorithm("Sha1", algorithm));
  CHECK(algorithm == DigestAlgorithm::Sha1);
  CHECK(parse_digest_algorithm("md5", algorithm));
  CHECK(algorithm == DigestAlgorithm::Md5);
  CHECK(parse_digest_algorithm("crc32", algorithm));
  CHECK(algorithm == DigestAlgorithm::Crc32);

  CHECK(!parse_digest_algorithm("sha512", algorithm));
  CHECK(!parse_digest_algorithm("", algorithm));
  CHECK(!parse_digest_algorithm("blake3", algorithm));

  CHECK_EQ(std::string(digest_algorithm_name(DigestAlgorithm::Sha256)),
           std::string("sha256"));
}

TEST(the_length_says_which_algorithm_it_is) {
  DigestAlgorithm algorithm = DigestAlgorithm::Sha256;
  CHECK(digest_algorithm_for_length(8, algorithm));
  CHECK(algorithm == DigestAlgorithm::Crc32);
  CHECK(digest_algorithm_for_length(32, algorithm));
  CHECK(algorithm == DigestAlgorithm::Md5);
  CHECK(digest_algorithm_for_length(40, algorithm));
  CHECK(algorithm == DigestAlgorithm::Sha1);
  CHECK(digest_algorithm_for_length(64, algorithm));
  CHECK(algorithm == DigestAlgorithm::Sha256);

  CHECK(!digest_algorithm_for_length(0, algorithm));
  CHECK(!digest_algorithm_for_length(63, algorithm));
  CHECK(!digest_algorithm_for_length(128, algorithm)); // sha512, unsupported.
}

// A digest arrives pasted, and it arrives in every shape.
TEST(a_pasted_digest_is_cleaned_up) {
  CHECK_EQ(normalise_digest("ABCDEF01"), std::string("abcdef01"));
  CHECK_EQ(normalise_digest("  abcdef01  "), std::string("abcdef01"));
  CHECK_EQ(normalise_digest("ab:cd:ef:01"), std::string("abcdef01"));
  CHECK_EQ(normalise_digest("ab cd ef 01"), std::string("abcdef01"));
  CHECK_EQ(normalise_digest("SHA256: abcdef01"), std::string("abcdef01"));
  CHECK_EQ(normalise_digest("sha256:abcdef01"), std::string("abcdef01"));
}

// Anything that is not hex is rejected outright rather than quietly turned
// into a digest that will never match.
TEST(something_that_is_not_a_digest_is_rejected) {
  CHECK_EQ(normalise_digest("not a digest"), std::string(""));
  CHECK_EQ(normalise_digest("abcdefgh"), std::string(""));
  CHECK_EQ(normalise_digest(""), std::string(""));
  CHECK_EQ(normalise_digest("../etc/passwd"), std::string(""));
}

TEST(comparing_a_digest_that_agrees) {
  const DigestCheck check =
      compare_digest(DigestAlgorithm::Sha256, kAbcSha256, kAbcSha256);
  CHECK(check.ran);
  CHECK(check.matched);
  CHECK(digest_check_summary(check).find("MATCH") != std::string::npos);
}

TEST(comparing_a_digest_that_does_not) {
  const DigestCheck check =
      compare_digest(DigestAlgorithm::Sha256, kEmptySha256, kAbcSha256);
  CHECK(check.ran);
  CHECK(!check.matched);

  const std::string summary = digest_check_summary(check);
  CHECK(summary.find("MISMATCH") != std::string::npos);
  // Both numbers, so the next question -- "then what is this file" -- can be
  // answered without retyping anything.
  CHECK(summary.find(kAbcSha256) != std::string::npos);
  CHECK(summary.find(kEmptySha256) != std::string::npos);
}

TEST(case_and_spacing_do_not_affect_the_verdict) {
  std::string shouty = kAbcSha256;
  for (char &c : shouty) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  const DigestCheck check =
      compare_digest(DigestAlgorithm::Sha256, "  " + shouty + "  ",
                     kAbcSha256);
  CHECK(check.ran);
  CHECK(check.matched);
}

// A digest of the wrong length is a mistake, not a mismatch: telling someone
// their file is wrong when they pasted half a digest would be worse than
// useless.
TEST(a_digest_of_the_wrong_length_is_a_mistake_not_a_failure) {
  const DigestCheck check =
      compare_digest(DigestAlgorithm::Sha256, "abcdef", kAbcSha256);
  CHECK(!check.ran);
  CHECK(!check.matched);
  CHECK(!check.error.empty());
  CHECK(digest_check_summary(check).find("MISMATCH") == std::string::npos);
}

TEST(a_nonsense_expectation_does_not_run) {
  const DigestCheck check =
      compare_digest(DigestAlgorithm::Sha256, "not a digest", kAbcSha256);
  CHECK(!check.ran);
  CHECK(!check.error.empty());
}

// ---------------------------------------------------------------- manifests

TEST(a_sha256sums_manifest_is_read) {
  const std::string text =
      std::string(kAbcSha256) + "  thing.bin\n" +
      std::string(kEmptySha256) + "  other.bin\n";

  const std::vector<ManifestEntry> entries = parse_manifest(text);
  CHECK_EQ(entries.size(), size_t{2});
  CHECK_EQ(entries[0].digest, std::string(kAbcSha256));
  CHECK_EQ(entries[0].name, std::string("thing.bin"));
  CHECK(!entries[0].binary);
}

// `sha256sum -b` writes an asterisk before the name; it is a mode marker, not
// part of the file name.
TEST(binary_mode_entries_are_read) {
  const std::string text = std::string(kAbcSha256) + " *thing.bin\n";
  const std::vector<ManifestEntry> entries = parse_manifest(text);
  CHECK_EQ(entries.size(), size_t{1});
  CHECK_EQ(entries[0].name, std::string("thing.bin"));
  CHECK(entries[0].binary);
}

TEST(manifests_tolerate_comments_blank_lines_and_crlf) {
  const std::string text = "# generated by something\n"
                           "\r\n"
                           "   \n" +
                           std::string(kAbcSha256) + "  thing.bin\r\n"
                           "not a checksum line at all\n";
  const std::vector<ManifestEntry> entries = parse_manifest(text);
  CHECK_EQ(entries.size(), size_t{1});
  CHECK_EQ(entries[0].name, std::string("thing.bin"));
}

TEST(manifests_of_other_algorithms_are_read_too) {
  // md5sum and sha1sum write the same shape.
  const std::string text = "d41d8cd98f00b204e9800998ecf8427e  a.bin\n"
                           "da39a3ee5e6b4b0d3255bfef95601890afd80709  b.bin\n";
  const std::vector<ManifestEntry> entries = parse_manifest(text);
  CHECK_EQ(entries.size(), size_t{2});
  CHECK_EQ(entries[0].digest.size(), size_t{32});
  CHECK_EQ(entries[1].digest.size(), size_t{40});
}

TEST(an_entry_is_found_by_name_and_by_basename) {
  const std::vector<ManifestEntry> entries =
      parse_manifest(std::string(kAbcSha256) + "  dist/thing.bin\n");

  CHECK(manifest_entry_for(entries, "dist/thing.bin") != nullptr);
  // A manifest sits beside what it lists, so the path you opened rarely
  // matches it exactly.
  CHECK(manifest_entry_for(entries, "/somewhere/else/thing.bin") != nullptr);
  CHECK(manifest_entry_for(entries, "other.bin") == nullptr);
  CHECK(manifest_entry_for({}, "thing.bin") == nullptr);
}

// Two entries with the same basename cannot be told apart, and picking one
// would be exactly the wrong thing for a tool whose job is certainty.
TEST(an_ambiguous_basename_matches_nothing) {
  const std::vector<ManifestEntry> entries =
      parse_manifest(std::string(kAbcSha256) + "  a/thing.bin\n" +
                     std::string(kEmptySha256) + "  b/thing.bin\n");

  CHECK(manifest_entry_for(entries, "/elsewhere/thing.bin") == nullptr);
  // But an exact name is still unambiguous.
  CHECK(manifest_entry_for(entries, "a/thing.bin") != nullptr);
}

// ------------------------------------------------------- end to end, on bytes

TEST(a_file_checks_out_against_its_real_digest) {
  const std::string contents = "abc";
  const Digests digests = hash_range(reader_for(contents), 0, contents.size());
  CHECK_EQ(digests.sha256, std::string(kAbcSha256));

  const DigestCheck check = compare_digest(
      DigestAlgorithm::Sha256, kAbcSha256,
      digest_from(digests, DigestAlgorithm::Sha256), "SHA256SUMS");
  CHECK(check.ran);
  CHECK(check.matched);
  CHECK(digest_check_summary(check).find("SHA256SUMS") != std::string::npos);
}

TEST(one_changed_byte_is_caught) {
  const std::string good = "the original contents";
  std::string bad = good;
  bad[4] = 'X';

  const Digests theirs = hash_range(reader_for(good), 0, good.size());
  const Digests ours = hash_range(reader_for(bad), 0, bad.size());

  const DigestCheck check =
      compare_digest(DigestAlgorithm::Sha256, theirs.sha256, ours.sha256);
  CHECK(check.ran);
  CHECK(!check.matched);
}

TEST(every_algorithm_can_be_the_one_checked) {
  const std::string contents = "abc";
  const Digests digests = hash_range(reader_for(contents), 0, contents.size());

  for (const DigestAlgorithm algorithm :
       {DigestAlgorithm::Crc32, DigestAlgorithm::Md5, DigestAlgorithm::Sha1,
        DigestAlgorithm::Sha256}) {
    const std::string value = digest_from(digests, algorithm);
    CHECK(!value.empty());

    const DigestCheck good = compare_digest(algorithm, value, value);
    CHECK(good.ran);
    CHECK(good.matched);

    // And flipping one character of the expectation is caught.
    std::string wrong = value;
    wrong[0] = (wrong[0] == '0') ? '1' : '0';
    const DigestCheck bad = compare_digest(algorithm, wrong, value);
    CHECK(bad.ran);
    CHECK(!bad.matched);
  }
}

TEST(an_empty_file_still_has_a_digest_to_check) {
  const std::string empty;
  const Digests digests = hash_range(reader_for(empty), 0, 0);
  CHECK_EQ(digests.sha256, std::string(kEmptySha256));

  const DigestCheck check =
      compare_digest(DigestAlgorithm::Sha256, kEmptySha256, digests.sha256);
  CHECK(check.matched);
}
