#include "buffer.h"
#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <thread>
#include <limits>
#include <stdexcept>
#include <string>
#include <unistd.h>

namespace {

// Writes `contents` to a uniquely named file that removes itself on scope exit.
class TempFile {
public:
  explicit TempFile(const std::string &contents) {
    static int counter = 0;
    path_ = std::filesystem::temp_directory_path() /
            ("hextui_test_" + std::to_string(++counter) + "_" +
             std::to_string(::getpid()) + ".bin");
    write(contents);
  }

  ~TempFile() {
    std::error_code ec;
    std::filesystem::remove(path_, ec);
  }

  TempFile(const TempFile &) = delete;
  TempFile &operator=(const TempFile &) = delete;

  void write(const std::string &contents) const {
    std::ofstream out(path_, std::ios::binary | std::ios::trunc);
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
  }

  std::string str() const { return path_.string(); }

private:
  std::filesystem::path path_;
};

Buffer make_buffer(const TempFile &file, size_t chunk = 1024) {
  return Buffer(file.str(), [] {}, chunk);
}

} // namespace

// Regression: this used to escape as an uncaught std::filesystem_error.
TEST(missing_file_throws_a_clean_error) {
  bool threw = false;
  try {
    Buffer buffer("/nonexistent/definitely/not/here.bin", [] {});
  } catch (const std::runtime_error &) {
    threw = true;
  }
  CHECK(threw);
}

TEST(directory_is_rejected) {
  bool threw = false;
  try {
    Buffer buffer(std::filesystem::temp_directory_path().string(), [] {});
  } catch (const std::runtime_error &) {
    threw = true;
  }
  CHECK(threw);
}

// Regression: file_size - 1 underflowed to SIZE_MAX on an empty file.
TEST(empty_file_does_not_underflow) {
  TempFile file("");
  Buffer buffer = make_buffer(file);

  CHECK_EQ(buffer.fileSize(), size_t{0});
  CHECK_EQ(buffer.getAbsoluteCursor(), size_t{0});

  buffer.goEnd();
  CHECK_EQ(buffer.getAbsoluteCursor(), size_t{0});

  buffer.moveRight(10);
  CHECK_EQ(buffer.getAbsoluteCursor(), size_t{0});

  uint8_t byte = 0;
  CHECK(!buffer.byteAt(0, byte));
}

TEST(reads_bytes_and_clamps_the_cursor) {
  TempFile file("ABCDEFGH");
  Buffer buffer = make_buffer(file);

  CHECK_EQ(buffer.fileSize(), size_t{8});

  uint8_t byte = 0;
  CHECK(buffer.byteAt(0, byte));
  CHECK_EQ(static_cast<char>(byte), 'A');
  CHECK(buffer.byteAt(7, byte));
  CHECK_EQ(static_cast<char>(byte), 'H');
  CHECK(!buffer.byteAt(8, byte)); // Past EOF

  buffer.goEnd();
  CHECK_EQ(buffer.getAbsoluteCursor(), size_t{7});

  buffer.moveRight(100); // Clamps rather than running past EOF
  CHECK_EQ(buffer.getAbsoluteCursor(), size_t{7});

  buffer.goHome();
  buffer.moveLeft(100); // Clamps rather than wrapping around
  CHECK_EQ(buffer.getAbsoluteCursor(), size_t{0});
}

// Regression: moveRight(cursor + amount) could overflow and wrap to a small
// value, teleporting the cursor backwards.
TEST(huge_move_amount_does_not_overflow) {
  TempFile file("ABCDEFGH");
  Buffer buffer = make_buffer(file);

  buffer.moveRight(std::numeric_limits<size_t>::max());
  CHECK_EQ(buffer.getAbsoluteCursor(), size_t{7});
}

// Regression: the inspector memcpy'd 8 bytes from near EOF using only a
// file-size check, reading past the end of the loaded vector.
TEST(readAt_refuses_partial_reads_at_eof) {
  TempFile file("ABCDEFGH");
  Buffer buffer = make_buffer(file);

  uint64_t wide = 0;
  CHECK(buffer.readAt(0, &wide, sizeof(wide))); // Exactly 8 bytes available
  CHECK(!buffer.readAt(1, &wide, sizeof(wide))); // Only 7 left
  CHECK(!buffer.readAt(7, &wide, sizeof(wide)));

  uint16_t narrow = 0;
  CHECK(buffer.readAt(6, &narrow, sizeof(narrow)));
  CHECK(!buffer.readAt(7, &narrow, sizeof(narrow))); // Would cross EOF
  CHECK(!buffer.readAt(8, &narrow, sizeof(narrow)));
}

// Regression: file_size was captured once in the constructor, so a file that
// grew or shrank while open kept reporting the stale size.
TEST(reload_picks_up_a_size_change) {
  TempFile file("ABCD");
  Buffer buffer = make_buffer(file);
  CHECK_EQ(buffer.fileSize(), size_t{4});

  file.write("ABCDEFGHIJKL");
  buffer.reload();
  CHECK_EQ(buffer.fileSize(), size_t{12});

  uint8_t byte = 0;
  CHECK(buffer.byteAt(11, byte));
  CHECK_EQ(static_cast<char>(byte), 'L');

  buffer.goEnd();
  CHECK_EQ(buffer.getAbsoluteCursor(), size_t{11});

  // Shrinking must pull the cursor back inside the file.
  file.write("AB");
  buffer.reload();
  CHECK_EQ(buffer.fileSize(), size_t{2});
  CHECK_EQ(buffer.getAbsoluteCursor(), size_t{1});
}

// The window must stay correct once the cursor moves beyond the first chunk.
TEST(window_follows_the_cursor_across_chunks) {
  std::string contents;
  contents.reserve(4096);
  for (size_t i = 0; i < 4096; ++i) {
    contents.push_back(static_cast<char>(i % 251));
  }
  TempFile file(contents);
  Buffer buffer = make_buffer(file, 64);

  for (size_t pos : {size_t{0}, size_t{63}, size_t{64}, size_t{200},
                     size_t{1000}, size_t{4095}}) {
    buffer.goHome();
    buffer.moveRight(pos);
    CHECK_EQ(buffer.getAbsoluteCursor(), pos);

    uint8_t byte = 0;
    CHECK(buffer.byteAt(pos, byte));
    CHECK_EQ(static_cast<int>(byte), static_cast<int>(pos % 251));
  }
}

// The watcher thread reloads the window (resizing the underlying vector) while
// the UI thread reads bytes out of it. Before the locking rework those touched
// the same members unsynchronised. Run under -fsanitize=thread to check.
TEST(concurrent_reads_while_the_file_changes) {
  std::string contents(4096, 'a');
  TempFile file(contents);
  Buffer buffer = make_buffer(file, 128);

  std::atomic<bool> stop{false};
  std::thread writer([&] {
    for (int i = 0; i < 40 && !stop; ++i) {
      std::string next(2048 + (i % 2048), static_cast<char>('a' + (i % 26)));
      file.write(next);
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  });

  for (int i = 0; i < 4000; ++i) {
    uint8_t byte = 0;
    buffer.byteAt(static_cast<size_t>(i % 4096), byte);
    uint64_t wide = 0;
    buffer.readAt(static_cast<size_t>(i % 2000), &wide, sizeof(wide));
    buffer.moveRight(1);
    buffer.moveLeft(1);
    (void)buffer.fileSize();
  }

  stop = true;
  writer.join();

  // The cursor must still be inside whatever the file ended up being.
  const size_t size = buffer.fileSize();
  CHECK(size == 0 || buffer.getAbsoluteCursor() < size);
}

TEST(chunk_size_changes_keep_the_cursor_readable) {
  std::string contents(2048, 'x');
  contents[1500] = 'Z';
  TempFile file(contents);
  Buffer buffer = make_buffer(file, 1024);

  buffer.goHome();
  buffer.moveRight(1500);
  buffer.setChunkSize(128);

  uint8_t byte = 0;
  CHECK(buffer.byteAt(1500, byte));
  CHECK_EQ(static_cast<char>(byte), 'Z');
}
