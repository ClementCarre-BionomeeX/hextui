#include "buffer.h"
#include "mapping.h"
#include "search.h"
#include "temp_file.h"
#include "test_harness.h"

#include <string>
#include <vector>

// Buffer has two ways of getting at bytes: the memory mapping, and the
// three-chunk window it used before mappings existed. On any machine that can
// map a file the mapping always wins, which would leave the fallback as dead
// code that nobody runs -- and a fallback nobody runs is a fallback that does
// not work.
//
// So every case here runs twice, once each way, and asserts the same things.

namespace {

// Turns mapping off for the duration and puts it back afterwards, including
// when a check fails partway through.
class WithoutMapping {
public:
  WithoutMapping() : was_(FileMapping::enabled()) {
    FileMapping::setEnabled(false);
  }
  ~WithoutMapping() { FileMapping::setEnabled(was_); }
  WithoutMapping(const WithoutMapping &) = delete;
  WithoutMapping &operator=(const WithoutMapping &) = delete;

private:
  bool was_;
};

Buffer make(const TempFile &file, size_t chunk = 64) {
  return Buffer(file.str(), [] {}, chunk);
}

// The body of each case, run once per backend.
void reads_every_offset() {
  std::string contents;
  for (size_t i = 0; i < 4096; ++i) {
    contents += static_cast<char>(i & 0xFF);
  }
  TempFile file(contents);
  Buffer buffer = make(file);

  CHECK_EQ(buffer.fileSize(), contents.size());

  // A deliberately small chunk size, so the windowed backend has to move its
  // window about while the mapped one does not care.
  for (const size_t offset : {size_t{0}, size_t{1}, size_t{63}, size_t{64},
                              size_t{1000}, size_t{4095}}) {
    buffer.moveTo(offset);
    uint8_t byte = 0;
    CHECK(buffer.byteAt(offset, byte));
    CHECK_EQ(int(byte), int(static_cast<uint8_t>(offset & 0xFF)));
  }
}

void reads_a_range_at_the_cursor() {
  TempFile file("0123456789abcdef");
  Buffer buffer = make(file);

  uint8_t got[4] = {};
  buffer.moveTo(4);
  CHECK(buffer.readAt(4, got, 4));
  CHECK_EQ(std::string(reinterpret_cast<char *>(got), 4), std::string("4567"));

  // Past the end is refused rather than half-filled.
  CHECK(!buffer.readAt(14, got, 4));
}

void copies_a_screenful() {
  std::string contents(2000, 'x');
  contents.replace(1500, 4, "HERE");
  TempFile file(contents);
  Buffer buffer = make(file);

  buffer.moveTo(1500);
  std::vector<uint8_t> window(8);
  const size_t got = buffer.copyFromWindow(1500, 8, window.data());
  CHECK_EQ(got, size_t{8});
  CHECK_EQ(std::string(reinterpret_cast<char *>(window.data()), 4),
           std::string("HERE"));
}

void reads_an_arbitrary_range() {
  std::string contents(5000, 'a');
  contents.replace(4990, 10, "0123456789");
  TempFile file(contents);
  Buffer buffer = make(file);

  const std::vector<uint8_t> tail = buffer.readRange(4990, 10);
  CHECK_EQ(tail.size(), size_t{10});
  CHECK_EQ(std::string(tail.begin(), tail.end()), std::string("0123456789"));

  CHECK(buffer.readRange(99999, 4).empty());
  CHECK(buffer.readRange(0, 0).empty());
}

void searches_the_whole_file() {
  std::string contents(200000, '.');
  contents.replace(150000, 6, "NEEDLE");
  TempFile file(contents);
  Buffer buffer = make(file);

  size_t hit = 0;
  CHECK(buffer.findNext(0, parse_pattern("\"NEEDLE\""), hit));
  CHECK_EQ(hit, size_t{150000});
  CHECK(buffer.findPrev(199999, parse_pattern("\"NEEDLE\""), hit));
  CHECK_EQ(hit, size_t{150000});

  CHECK(buffer.findNext(0, parse_pattern("re:N[EX]+DLE"), hit));
  CHECK_EQ(hit, size_t{150000});
}

void highlights_what_is_on_screen() {
  TempFile file("..PNG......PNG..");
  Buffer buffer = make(file);

  const std::vector<ByteRange> hits =
      buffer.matchesInWindow(0, 16, parse_pattern("\"PNG\""));
  CHECK_EQ(hits.size(), size_t{2});
  if (hits.size() == 2) {
    CHECK_EQ(hits[0].begin, size_t{2});
    CHECK_EQ(hits[1].begin, size_t{11});
  }
}

void sweeps_the_file_through_the_block_reader() {
  std::string contents(10000, 'z');
  TempFile file(contents);
  Buffer buffer = make(file);

  const BlockReader read = buffer.blockReader();
  std::vector<uint8_t> block(4096);
  size_t total = 0;
  size_t offset = 0;
  while (true) {
    const size_t got = read(offset, block.data(), block.size());
    if (got == 0) {
      break;
    }
    total += got;
    offset += got;
  }
  CHECK_EQ(total, contents.size());
}

void notices_the_file_changing() {
  TempFile file("original contents here");
  Buffer buffer = make(file);
  CHECK_EQ(buffer.fileSize(), size_t{22});

  file.write("short");
  buffer.reload();
  CHECK_EQ(buffer.fileSize(), size_t{5});

  uint8_t byte = 0;
  CHECK(buffer.byteAt(0, byte));
  CHECK_EQ(int(byte), int('s'));
  CHECK(!buffer.byteAt(10, byte)); // Past the new end.
}

void handles_an_empty_file() {
  TempFile file("");
  Buffer buffer = make(file);
  CHECK_EQ(buffer.fileSize(), size_t{0});

  uint8_t byte = 0;
  CHECK(!buffer.byteAt(0, byte));
  CHECK(buffer.readRange(0, 4).empty());
}

// Runs `body` under the mapping and then under the window.
void both_ways(void (*body)()) {
  body();
  WithoutMapping off;
  body();
}

} // namespace

TEST(both_backends_read_every_offset) { both_ways(reads_every_offset); }
TEST(both_backends_read_a_range) { both_ways(reads_a_range_at_the_cursor); }
TEST(both_backends_copy_a_screenful) { both_ways(copies_a_screenful); }
TEST(both_backends_read_an_arbitrary_range) {
  both_ways(reads_an_arbitrary_range);
}
TEST(both_backends_search_the_whole_file) { both_ways(searches_the_whole_file); }
TEST(both_backends_highlight_matches) { both_ways(highlights_what_is_on_screen); }
TEST(both_backends_sweep_through_the_block_reader) {
  both_ways(sweeps_the_file_through_the_block_reader);
}
TEST(both_backends_notice_the_file_changing) {
  both_ways(notices_the_file_changing);
}
TEST(both_backends_handle_an_empty_file) { both_ways(handles_an_empty_file); }

// The switch itself has to work, or every case above ran twice on the same
// backend and proved half as much as it looks like it did.
TEST(turning_mapping_off_actually_changes_the_backend) {
  TempFile file("some contents to map");

  // With mapping on (the default here), a file maps.
  FileMapping mapped;
  std::string error;
  CHECK_EQ(mapped.open(file.str(), error), FileMapping::supported());

  {
    WithoutMapping off;
    CHECK(!FileMapping::enabled());
    FileMapping unmapped;
    CHECK(!unmapped.open(file.str(), error));
    CHECK(!error.empty());
  }
  CHECK_EQ(FileMapping::enabled(), FileMapping::supported());
}

// The windowed backend can only answer for what it has loaded; the mapped one
// can answer for anything. That difference is real and worth pinning, so a
// later change that quietly reintroduces the window limit is noticed.
TEST(the_mapped_backend_reaches_beyond_the_loaded_window) {
  std::string contents(100000, 'q');
  contents.replace(99990, 5, "FARAW");
  TempFile file(contents);

  Buffer buffer = make(file, /*chunk=*/64);
  buffer.moveTo(0); // The window is at the start of the file.

  uint8_t got[5] = {};
  const size_t copied = buffer.copyFromWindow(99990, 5, got);
  if (FileMapping::supported() && FileMapping::enabled()) {
    CHECK_EQ(copied, size_t{5});
    CHECK_EQ(std::string(reinterpret_cast<char *>(got), 5),
             std::string("FARAW"));
  }

  WithoutMapping off;
  Buffer windowed = make(file, /*chunk=*/64);
  windowed.moveTo(0);
  CHECK_EQ(windowed.copyFromWindow(99990, 5, got), size_t{0});
}
