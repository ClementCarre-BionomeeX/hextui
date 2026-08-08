// A Kaitai schema, and a file to apply it to, both arbitrary.
//
// The schema is the more interesting half: it is a small language with
// user-supplied sizes, repeat counts and expressions, and hextui runs it
// against bytes. A `.ksy` is something you might be handed alongside a file.
#include "fuzz_common.h"
#include "ksy.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  std::string schema, subject;
  split_input(data, size, schema, subject);

  KsySpec spec;
  std::string error;
  if (!load_ksy(schema, spec, error)) {
    return 0; // Rejecting a schema is a fine outcome; it just ends here.
  }

  const uint8_t *bytes =
      reinterpret_cast<const uint8_t *>(subject.data());
  const Structure structure =
      apply_ksy(spec, reader_over(bytes, subject.size()), subject.size());

  // The same invariant the built-in parsers keep: no field may describe bytes
  // the file does not have.
  for (const Field &field : structure.fields) {
    if (field.offset > subject.size() ||
        field.length > subject.size() - field.offset) {
      __builtin_trap();
    }
  }
  return 0;
}
