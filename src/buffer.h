#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// A windowed, read-only view over a file.
//
// Only a few chunks around the cursor are held in memory at a time. A watcher
// thread polls the file's mtime and reloads the window when it changes, so
// every member touched by both threads lives behind `mutex_`. Public methods
// take the lock; private `*Locked` helpers assume the caller already holds it.
class Buffer {
public:
  // Throws std::runtime_error if `file` is not a readable regular file.
  explicit Buffer(const std::string &file, std::function<void()> rcb,
                  size_t chunk = 1024);
  ~Buffer();

  Buffer(const Buffer &) = delete;
  Buffer &operator=(const Buffer &) = delete;

  // Immutable after construction, so it needs no lock.
  const std::string &filename() const { return filename_; }

  size_t fileSize() const;
  size_t getAbsoluteCursor() const;
  size_t chunkSize() const;
  void setChunkSize(size_t chunk);

  // Reads a single byte. Returns false when `abs_pos` is past EOF or outside
  // the currently loaded window.
  bool byteAt(size_t abs_pos, uint8_t &out) const;

  // Copies `n` bytes starting at `abs_pos` into `dst`. Returns false, leaving
  // `dst` untouched, unless all `n` bytes are within both the file and the
  // loaded window.
  bool readAt(size_t abs_pos, void *dst, size_t n) const;

  void moveLeft(size_t amount = 1);
  void moveRight(size_t amount = 1);
  void goHome();
  void goEnd();
  void reload();

private:
  size_t whichChunkAreWeLocked(size_t position) const;
  void loadChunkLocked(size_t chunk);
  void checkChunksLocked(size_t new_position, bool force = false);
  void refreshFileSizeLocked();
  void watchFileChanges();

  mutable std::mutex mutex_;

  // Lets the destructor wake the watcher instead of waiting out its poll.
  std::mutex wake_mutex_;
  std::condition_variable wake_cv_;

  // Guarded by mutex_.
  std::vector<uint8_t> data_;
  size_t absolute_cursor_ = 0; // Absolute cursor in file
  size_t chunk_size_ = 1024;
  size_t file_size_ = 0;
  size_t chunk_offset_ = 0; // Offset of the first loaded byte in the file
  size_t current_chunk_ = 0;

  const std::string filename_;
  std::function<void()> render_callback_;

  std::atomic<bool> running_{true};
  std::filesystem::file_time_type last_write_time_;
  std::thread watcher_thread_; // Declared last: started once all else is ready.
};
