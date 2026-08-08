// The regular expression engine: compile an arbitrary pattern, then run it
// over arbitrary bytes.
//
// The linear-time guarantee is the whole argument for writing this engine
// rather than using std::regex, so a target that hangs is as much a finding
// as one that crashes -- libFuzzer's own timeout catches that.
#include "fuzz_common.h"
#include "regexp.h"
#include "search.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  std::string pattern, subject;
  split_input(data, size, pattern, subject);

  // Through parse_pattern as well, since that is the door the `/` prompt
  // uses and it has its own hex and quoted forms to get wrong.
  parse_pattern(pattern);

  const Regexp regex(pattern);
  if (!regex.ok()) {
    return 0;
  }

  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(subject.data());

  size_t begin = 0, end = 0;
  if (regex.search(bytes, subject.size(), 0, true, true, begin, end)) {
    if (begin > end || end > subject.size()) {
      __builtin_trap(); // A match outside the subject it was given.
    }
    if (end - begin > Regexp::kMaxMatch) {
      __builtin_trap(); // The cap the block-at-a-time search relies on.
    }
  }

  // Anchored matching, and starting partway in, are separate paths.
  size_t match_end = 0;
  regex.matchesAt(bytes, subject.size(), subject.size() / 2, false, false,
                  match_end);
  regex.search(bytes, subject.size(), subject.size() / 2, false, false, begin,
               end);
  return 0;
}
