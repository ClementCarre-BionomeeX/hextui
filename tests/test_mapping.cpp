#include "mapping.h"
#include "temp_file.h"
#include "test_harness.h"

#include <string>
#include <thread>
#include <vector>

TEST(mapping_reads_a_file) {
  TempFile file("hello, mapping");
  FileMapping mapping;
  std::string error;
  CHECK(mapping.open(file.str(), error));
  CHECK(mapping.valid());
  CHECK_EQ(mapping.size(), size_t{14});

  uint8_t buffer[16] = {};
  CHECK_EQ(mapping.read(0, buffer, 5), size_t{5});
  CHECK_EQ(std::string(reinterpret_cast<char *>(buffer), 5),
           std::string("hello"));

  CHECK_EQ(mapping.read(7, buffer, 7), size_t{7});
  CHECK_EQ(std::string(reinterpret_cast<char *>(buffer), 7),
           std::string("mapping"));
}

TEST(mapping_clamps_a_read_to_the_end) {
  TempFile file("12345");
  FileMapping mapping;
  std::string error;
  CHECK(mapping.open(file.str(), error));

  uint8_t buffer[32] = {};
  CHECK_EQ(mapping.read(3, buffer, 100), size_t{2});
  CHECK_EQ(mapping.read(5, buffer, 1), size_t{0}); // Exactly at the end.
  CHECK_EQ(mapping.read(99, buffer, 1), size_t{0});
  CHECK_EQ(mapping.read(0, buffer, 0), size_t{0});
  CHECK_EQ(mapping.read(0, nullptr, 4), size_t{0});
}

// Zero-length mappings do not exist, so an empty file maps to nothing -- and
// that must not be reported as a failure.
TEST(mapping_an_empty_file_succeeds_with_nothing_in_it) {
  TempFile file("");
  FileMapping mapping;
  std::string error;
  CHECK(mapping.open(file.str(), error));
  CHECK(!mapping.valid());
  CHECK_EQ(mapping.size(), size_t{0});

  uint8_t buffer[4] = {};
  CHECK_EQ(mapping.read(0, buffer, 4), size_t{0});
}

TEST(mapping_a_missing_file_fails_with_a_reason) {
  FileMapping mapping;
  std::string error;
  CHECK(!mapping.open("/nonexistent/hextui/nothing.bin", error));
  CHECK(!error.empty());
  CHECK(!mapping.valid());
}

TEST(mapping_refuses_something_that_is_not_a_regular_file) {
  FileMapping mapping;
  std::string error;
  CHECK(!mapping.open("/dev/null", error));
  CHECK(!mapping.valid());
}

TEST(mapping_can_be_closed_and_reopened) {
  TempFile first("aaaa");
  TempFile second("bbbbbbbb");
  FileMapping mapping;
  std::string error;

  CHECK(mapping.open(first.str(), error));
  CHECK_EQ(mapping.size(), size_t{4});
  CHECK(mapping.open(second.str(), error)); // Implicitly closes the first.
  CHECK_EQ(mapping.size(), size_t{8});

  mapping.close();
  CHECK(!mapping.valid());
  CHECK_EQ(mapping.size(), size_t{0});
  mapping.close(); // Twice is not a crash.
}

TEST(mapping_reads_every_offset_of_a_larger_file) {
  std::string contents;
  for (size_t i = 0; i < 200000; ++i) {
    contents += static_cast<char>(i & 0xFF);
  }
  TempFile file(contents);

  FileMapping mapping;
  std::string error;
  CHECK(mapping.open(file.str(), error));
  CHECK_EQ(mapping.size(), contents.size());

  // Spot-check across the whole thing, including the last byte.
  uint8_t byte = 0;
  for (size_t offset : {size_t{0}, size_t{1}, size_t{4095}, size_t{4096},
                        size_t{65535}, size_t{131072},
                        contents.size() - 1}) {
    CHECK_EQ(mapping.read(offset, &byte, 1), size_t{1});
    CHECK_EQ(int(byte), int(static_cast<uint8_t>(offset & 0xFF)));
  }
}

// The whole reason FileMapping is a class rather than four lines of mmap.
//
// Reading past the end of a mapping raises SIGBUS, which kills the process --
// and a file can be shortened after it was mapped. hextui watches files for
// changes precisely because they are expected to move underneath it, and `>`
// and `cp` both truncate in place. Without the guard this test is a crash,
// not a failure.
TEST(mapping_survives_the_file_being_truncated_underneath_it) {
  const size_t big = 1u << 20; // Comfortably more than one page.
  TempFile file(std::string(big, 'x'));

  FileMapping mapping;
  std::string error;
  CHECK(mapping.open(file.str(), error));
  CHECK_EQ(mapping.size(), big);

  // Reading the far end works while the file is whole.
  std::vector<uint8_t> buffer(4096);
  CHECK_EQ(mapping.read(big - 4096, buffer.data(), 4096), size_t{4096});

  // Now shorten it to nothing, leaving the mapping pointing at pages that no
  // longer have a file behind them.
  file.write("");

  // The read comes back short instead of killing the process. Whether it
  // reports 0 or the full amount depends on what the kernel still has in the
  // page cache; what it must never do is crash.
  const size_t got = mapping.read(big - 4096, buffer.data(), 4096);
  CHECK(got <= size_t{4096});

  // And the object is still usable afterwards: the guard must not have left
  // anything in a broken state.
  const size_t again = mapping.read(0, buffer.data(), 16);
  CHECK(again <= size_t{16});
}

// The guard is per-thread, and both the render thread and the watcher read.
TEST(mapping_reads_from_several_threads_at_once) {
  std::string contents;
  for (size_t i = 0; i < 100000; ++i) {
    contents += static_cast<char>(i & 0xFF);
  }
  TempFile file(contents);

  FileMapping mapping;
  std::string error;
  CHECK(mapping.open(file.str(), error));

  std::atomic<int> wrong{0};
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([&mapping, &wrong, &contents] {
      uint8_t byte = 0;
      for (size_t i = 0; i < contents.size(); i += 997) {
        if (mapping.read(i, &byte, 1) != 1 ||
            byte != static_cast<uint8_t>(i & 0xFF)) {
          ++wrong;
        }
      }
    });
  }
  for (std::thread &thread : threads) {
    thread.join();
  }
  CHECK_EQ(wrong.load(), 0);
}

TEST(mapping_reports_whether_this_build_can_map_at_all) {
  // Nothing to assert about the value -- it is a property of the platform --
  // beyond it agreeing with whether opening a real file works.
  TempFile file("x");
  FileMapping mapping;
  std::string error;
  const bool opened = mapping.open(file.str(), error);
  CHECK_EQ(opened, FileMapping::supported());
}
