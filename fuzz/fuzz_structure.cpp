// The seven hand-written format parsers, against arbitrary bytes.
//
// These follow lengths taken from the file itself -- a PNG chunk length, a
// ZIP central directory offset, an ELF section header table -- which is the
// classic way to be walked off the end of a buffer by a file that lies.
#include "fuzz_common.h"
#include "structure.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  const Structure structure = parse_structure(reader_over(data, size), size);

  // Walk what came back the way the view does. A field whose offset or length
  // ran past the end of the file would show up here rather than as a wrong
  // answer nobody noticed.
  for (const Field &field : structure.fields) {
    if (field.offset > size || field.length > size - field.offset) {
      __builtin_trap(); // The invariant every parser is supposed to keep.
    }
  }

  // And the navigation the `f`/`F` keys do over the result.
  size_t at = 0;
  for (int i = 0; i < 8 && next_field_start(structure, at, at); ++i) {
  }
  for (int i = 0; i < 8 && previous_field_start(structure, at, at); ++i) {
  }
  field_at(structure, size / 2);
  field_path(structure, size / 2);
  return 0;
}
