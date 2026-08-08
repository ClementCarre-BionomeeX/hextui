#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// A read-only memory map of a whole file.
//
// What this buys is not speed. Searching is already sequential and I/O-bound,
// and the page cache was serving the old `pread` path just as well. What it
// buys is that random access to any offset of a 5 GiB file costs nothing and
// needs no bookkeeping -- the three-chunk window in Buffer, whose arithmetic
// caused several of the bugs fixed in 0.1.0, has nothing left to do.
//
// The reason this is a class of its own rather than four lines inside Buffer
// is the failure mode. Reading past the end of a mapping does not return an
// error: it raises SIGBUS and kills the process. And a file can be shortened
// after it was mapped -- hextui watches files for changes precisely because
// they are expected to move underneath it. `>` redirect and `cp` both
// truncate in place.
//
// So every read here runs under a SIGBUS guard: if the fault lands inside
// this mapping, the read comes back short instead of the program dying. That
// is the behaviour the `pread` path already had, and losing it would have
// been a regression dressed up as an optimisation.
class FileMapping {
public:
  FileMapping() = default;
  ~FileMapping();

  FileMapping(const FileMapping &) = delete;
  FileMapping &operator=(const FileMapping &) = delete;

  // Maps `path`. False with a reason in `error`; the object stays closed.
  // An empty file is *not* an error but maps to nothing, since there is no
  // such thing as a zero-length mapping.
  bool open(const std::string &path, std::string &error);
  void close();

  bool valid() const { return data_ != nullptr; }

  // The size at the moment the file was mapped. Reads are clamped to it, but
  // see the note above: the file may have grown or shrunk since.
  size_t size() const { return size_; }

  // Copies up to `n` bytes from `offset` into `dst`, returning how many were
  // copied. Short reads are normal: past the end of the file, and after the
  // file has been truncated underneath the mapping.
  size_t read(size_t offset, uint8_t *dst, size_t n) const;

  // Whether this build can map files at all. False on platforms without
  // mmap, where Buffer keeps its old read path.
  static bool supported();

  // Turns mapping off for the rest of the process, so Buffer falls back to
  // reading a window at a time.
  //
  // Two reasons this exists. It is an escape hatch -- mmap on a network or
  // synthetic filesystem can behave in ways a plain read does not -- and it
  // is what keeps the fallback path exercised. A fallback nobody runs is a
  // fallback that does not work. Also honoured from HEXTUI_NO_MMAP.
  static void setEnabled(bool enabled);
  static bool enabled();

private:
  const uint8_t *data_ = nullptr;
  size_t size_ = 0;
};
