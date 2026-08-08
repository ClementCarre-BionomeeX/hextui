// A driver for the fuzz targets that does not need libFuzzer.
//
// libFuzzer ships with clang and is much better at this. But a harness that
// only runs on a machine with clang is a harness that mostly does not run,
// and hextui has been bitten by exactly that shape of thing before -- the
// build matrix that had never executed until 1.1.1, and every release since
// 0.5.0 being GCC-only without anyone knowing.
//
// So the same targets build two ways. With clang they are real libFuzzer
// binaries, coverage-guided and thorough. With anything else they get this:
// a corpus reader and a dumb mutator, run under AddressSanitizer, which is
// enough to keep the targets compiling, keep them exercised in CI, and replay
// a reproducer on any machine.
//
//   fuzz_structure corpus/            mutate from a corpus, default rounds
//   fuzz_structure corpus/ -runs=50000
//   fuzz_structure crash-file         replay exactly one input
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

namespace {

std::vector<uint8_t> read_file(const std::filesystem::path &path) {
  std::ifstream file(path, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(file)),
                              std::istreambuf_iterator<char>());
}

// Deliberately crude. Coverage-guided mutation is what libFuzzer is for; this
// only has to be varied enough to shake out the obvious, and reproducible so
// a failure can be repeated.
void mutate(std::vector<uint8_t> &data, std::mt19937_64 &rng) {
  if (data.empty()) {
    data.push_back(static_cast<uint8_t>(rng()));
    return;
  }

  switch (rng() % 6) {
  case 0: // Flip a bit.
    data[rng() % data.size()] ^= static_cast<uint8_t>(1u << (rng() % 8));
    break;
  case 1: // Replace a byte, favouring the values that mean something.
    data[rng() % data.size()] = [&rng]() -> uint8_t {
      static const uint8_t interesting[] = {0x00, 0x01, 0x7f, 0x80, 0xff,
                                            0x20, 0x0a, 0x5c, 0x22, 0x3a};
      return (rng() % 2) ? interesting[rng() % sizeof(interesting)]
                         : static_cast<uint8_t>(rng());
    }();
    break;
  case 2: // Truncate: the case that finds "reads past the end".
    data.resize(rng() % data.size());
    break;
  case 3: { // Insert a run.
    const size_t at = rng() % (data.size() + 1);
    const size_t count = 1 + rng() % 8;
    data.insert(data.begin() + static_cast<long>(at), count,
                static_cast<uint8_t>(rng()));
    break;
  }
  case 4: { // Delete a run.
    const size_t at = rng() % data.size();
    const size_t count = 1 + rng() % (data.size() - at);
    data.erase(data.begin() + static_cast<long>(at),
               data.begin() + static_cast<long>(at + count));
    break;
  }
  default: { // Splice a chunk of the input over itself.
    const size_t from = rng() % data.size();
    const size_t to = rng() % data.size();
    const size_t count = 1 + rng() % (data.size() - std::max(from, to));
    std::memmove(data.data() + to, data.data() + from, count);
    break;
  }
  }

  // A cap, so a run of insertions cannot turn into a memory test.
  if (data.size() > (1u << 16)) {
    data.resize(1u << 16);
  }
}

} // namespace

int main(int argc, char **argv) {
  std::vector<std::filesystem::path> inputs;
  size_t runs = 20000;
  uint64_t seed = 0x5eed5eed5eed5eedull;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg.rfind("-runs=", 0) == 0) {
      runs = std::strtoull(arg.c_str() + 6, nullptr, 10);
      continue;
    }
    if (arg.rfind("-seed=", 0) == 0) {
      seed = std::strtoull(arg.c_str() + 6, nullptr, 10);
      continue;
    }
    inputs.push_back(arg);
  }

  // Gather the corpus: every file named, and every file in every directory
  // named.
  std::vector<std::vector<uint8_t>> corpus;
  std::vector<std::filesystem::path> named;
  for (const std::filesystem::path &path : inputs) {
    std::error_code code;
    if (std::filesystem::is_directory(path, code)) {
      for (const auto &entry : std::filesystem::directory_iterator(path, code)) {
        if (entry.is_regular_file()) {
          corpus.push_back(read_file(entry.path()));
        }
      }
    } else if (std::filesystem::is_regular_file(path, code)) {
      corpus.push_back(read_file(path));
      named.push_back(path);
    }
  }

  // Named files on their own mean "replay these and stop", which is how a
  // reproducer is checked.
  if (!named.empty() && named.size() == inputs.size()) {
    for (size_t i = 0; i < corpus.size(); ++i) {
      std::printf("replaying %s (%zu bytes)\n", named[i].string().c_str(),
                  corpus[i].size());
      LLVMFuzzerTestOneInput(corpus[i].data(), corpus[i].size());
    }
    std::printf("replayed %zu input(s) without crashing\n", corpus.size());
    return 0;
  }

  if (corpus.empty()) {
    corpus.push_back({});
  }

  // The corpus itself first: a seed that already crashes is worth knowing
  // about before any mutation muddies which input was responsible.
  for (const std::vector<uint8_t> &input : corpus) {
    LLVMFuzzerTestOneInput(input.data(), input.size());
  }

  std::mt19937_64 rng(seed);
  std::vector<uint8_t> scratch;
  for (size_t i = 0; i < runs; ++i) {
    scratch = corpus[rng() % corpus.size()];
    const size_t rounds = 1 + rng() % 4;
    for (size_t r = 0; r < rounds; ++r) {
      mutate(scratch, rng);
    }
    LLVMFuzzerTestOneInput(scratch.data(), scratch.size());
  }

  std::printf("%zu runs, %zu corpus entries, seed %llu: no crashes\n", runs,
              corpus.size(), static_cast<unsigned long long>(seed));
  return 0;
}
