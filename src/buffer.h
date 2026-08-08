#pragma once

#include "mapping.h"
#include "reader.h"
#include "search.h"

#include <memory>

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
// thread reports changes to the file (via inotify where available, polling
// otherwise) and reloads the window, so every member touched by both threads
// lives behind `mutex_`. Public methods take the lock; private `*Locked`
// helpers assume the caller already holds it.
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
  void moveTo(size_t position);
  void goHome();
  void goEnd();
  void reload();

  // Whole-file search, independent of what is currently resident. Both wrap
  // around the end of the file and skip the match under the cursor, so
  // repeating them walks through every occurrence. Return false only when the
  // pattern does not occur at all.
  bool findNext(size_t from, const SearchPattern &pattern, size_t &out) const;
  bool findPrev(size_t from, const SearchPattern &pattern, size_t &out) const;

  // Matches overlapping [start, start + length), taken from the resident
  // window only: this runs on every frame to tint what is on-screen and must
  // not touch the disk. Ranges rather than starts, because a regex match has
  // no width the caller could assume.
  std::vector<ByteRange> matchesInWindow(size_t start, size_t length,
                                         const SearchPattern &pattern) const;

  // Reads straight from the file, regardless of what is resident. For export
  // and for one-off inspection; it touches the disk, so not per frame.
  std::vector<uint8_t> readRange(size_t start, size_t length) const;

  // Copies whatever of [start, start+length) is currently resident into `dst`,
  // returning how many bytes were written. Cheap enough to call per row.
  size_t copyFromWindow(size_t start, size_t length, uint8_t *dst) const;

  // A reader over the whole file, for the passes that have to see all of it:
  // hashing, diffing, the minimap and the structure parsers.
  //
  // The returned callback owns its own open stream, so one pass costs one
  // open rather than one per block. It captures the file size as it was when
  // this was called: a pass that ran while the file grew would otherwise see
  // a moving end.
  BlockReader blockReader() const;

private:
  size_t whichChunkAreWeLocked(size_t position) const;
  void loadChunkLocked(size_t chunk);
  void checkChunksLocked(size_t new_position, bool force = false);
  void refreshFileSizeLocked();

  // Bytes from the file, from wherever they are coming from: the mapping when
  // there is one, the resident window otherwise. Returns how many were
  // copied, which may be fewer than asked for at the end of the file or --
  // on the windowed path -- outside what is loaded.
  size_t readLocked(size_t offset, uint8_t *dst, size_t n) const;

  void remapLocked();

  // Scan for the first/last match whose start lies in [begin, end).
  bool scanForward(size_t begin, size_t end, const SearchPattern &pattern,
                   size_t &out) const;
  bool scanBackward(size_t begin, size_t end, const SearchPattern &pattern,
                    size_t &out) const;

  // The same, for a `re:` pattern. Separate because a regex has no fixed
  // width: the blocks overlap by the engine's maximum match instead, and the
  // backward case is a forward pass that keeps the last hit rather than a
  // scan from the far end.
  bool scanForwardRegex(size_t begin, size_t end, const SearchPattern &pattern,
                        size_t &out) const;
  bool scanBackwardRegex(size_t begin, size_t end, const SearchPattern &pattern,
                         size_t &out) const;

  void watchFileChanges();
  // Returns false if the file has not changed; updates last_write_time_ if it
  // has. Shared by both watcher strategies.
  bool consumeFileChange();
  void notifyChanged();

  mutable std::mutex mutex_;

  // Lets the destructor wake the watcher instead of waiting out its poll.
  // The condition variable serves the portable path; the descriptor is how the
  // same interruption reaches a blocking poll() on the inotify path. -1 when
  // that path is not in use.
  std::mutex wake_mutex_;
  std::condition_variable wake_cv_;
  int wake_fd_ = -1;

  // Guarded by mutex_.
  //
  // The whole file, mapped, when the platform and the file allow it. Held by
  // shared_ptr so a whole-file pass can keep the mapping it started with
  // alive across a reload rather than having the ground move under it.
  // Null when mapping was not possible, and then `data_` below is the only
  // source of bytes.
  std::shared_ptr<FileMapping> mapping_;

  // The three-chunk window. Unused, and left empty, whenever `mapping_` is
  // live: the kernel's page cache does this job better than the arithmetic
  // that used to live here.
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
