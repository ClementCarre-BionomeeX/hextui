// The text formats hextui reads back from disk, all through one target.
//
// None of these are attacker-supplied in the usual sense, but all of them are
// hand-editable by design -- the notes file says so in its own header -- and
// "hand-editable" means "will eventually contain something unexpected".
#include "config.h"
#include "digest_check.h"
#include "excmd.h"
#include "fuzz_common.h"
#include "sidecar.h"
#include "yaml.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  const std::string text = as_string(data, size);

  // The YAML reader, which the config file and every .ksy go through.
  YamlNode node;
  std::string error;
  parse_yaml(text, node, error);

  // The config file, including its colour and range validation.
  parse_config(text);

  // Marks, notes and remembered searches. This one round-trips: what comes
  // out has to survive being written and read again.
  const Sidecar sidecar = parse_sidecar(text);
  const Sidecar again = parse_sidecar(format_sidecar(sidecar, "fuzz"));
  if (again.marks.size() != sidecar.marks.size() ||
      again.notes.size() != sidecar.notes.size()) {
    __builtin_trap(); // The format promised to round-trip and did not.
  }

  // Checksum manifests, and a digest pasted by hand.
  parse_manifest(text);
  normalise_digest(text);

  // The `:` command line.
  parse_ex(text);
  return 0;
}
