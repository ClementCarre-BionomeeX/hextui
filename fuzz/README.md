# Fuzzing hextui

hextui exists to be pointed at files somebody else produced, which is exactly
the threat model a fuzzer is for. Four targets drive everything that consumes
untrusted bytes:

| Target | What it feeds |
| --- | --- |
| `fuzz_structure` | the seven hand-written format parsers, and the field navigation over their output |
| `fuzz_ksy` | a Kaitai schema *and* a file to apply it to — the schema is the more interesting half |
| `fuzz_regexp` | the regex compiler and the matcher |
| `fuzz_text` | the YAML reader, the config file, the notes sidecar, checksum manifests, pasted digests, and the `:` command line |

## Running them

With clang you get real libFuzzer binaries:

```sh
CXX=clang++ cmake -S . -B build-fuzz -DCMAKE_BUILD_TYPE=Debug \
    -DHEXTUI_BUILD_FUZZERS=ON -DHEXTUI_BUILD_TESTS=OFF
cmake --build build-fuzz -j
./build-fuzz/fuzz/fuzz_structure fuzz/corpus/structure       # runs until it finds something
./build-fuzz/fuzz/fuzz_structure fuzz/corpus/structure -max_total_time=300
```

With anything else the same targets link a small corpus-and-mutate driver
instead, so they still build, still run, and can still replay a reproducer:

```sh
cmake -S . -B build-fuzz -DCMAKE_BUILD_TYPE=Debug -DHEXTUI_BUILD_FUZZERS=ON
cmake --build build-fuzz -j
./build-fuzz/fuzz/fuzz_structure fuzz/corpus/structure -runs=100000 -seed=7
./build-fuzz/fuzz/fuzz_structure crash-abc123        # replay one input
```

That fallback is not a nicety. A harness that only runs on a machine with
clang is a harness that mostly does not run, and this project has been bitten
by that shape of thing before: the CI matrix that had never executed until
1.1.1, by which time every release since 0.5.0 had been quietly GCC-only.

Both flavours build with AddressSanitizer and UndefinedBehaviorSanitizer. A
fuzzer without a sanitizer only finds the crashes that were going to happen
anyway.

## What counts as a finding

Any crash, hang, or sanitizer report. On top of that the targets assert two
invariants the rest of hextui relies on, with `__builtin_trap`:

- **No field may describe bytes the file does not have.** Every parser clamps
  offsets and lengths to the file size; `fuzz_structure` and `fuzz_ksy` check
  the result rather than trusting it.
- **No regex match may exceed `Regexp::kMaxMatch`**, or run outside the
  subject. The block-at-a-time whole-file search overlaps its reads by exactly
  that much, so a longer match would be found or missed depending on where a
  block boundary happened to fall.

A parser rejecting an input is not a finding. Every one of these is allowed to
refuse anything; what none may do is read out of bounds, loop forever, or
exhaust memory.

## Checking the harness itself

A fuzzer that never fails may not be doing anything. This one was checked by
deliberately removing the length clamp in `structure.cpp`:

```
field.length = std::min(length, w.size() - offset);   ->   field.length = length;
```

and re-running, which died with SIGILL on the invariant above. Worth repeating
if the targets are ever substantially rewritten.

## The corpus

`corpus/` holds valid inputs — a real PNG, GIF, BMP, ELF, ZIP and RIFF, four
Kaitai schemas with matching payloads, ten patterns with subjects, and one of
each text format. A mutator starting from a real PNG reaches the interesting
parts of a PNG parser far sooner than one starting from noise.

Targets taking two inputs (`fuzz_ksy`, `fuzz_regexp`) split the buffer at the
first NUL byte: schema then file, pattern then subject.

New corpus entries are welcome, and a crashing input belongs here as a
regression seed once it is fixed.
