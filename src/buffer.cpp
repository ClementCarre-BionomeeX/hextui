#include "buffer.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>

#if defined(__linux__)
#define HEXTUI_HAVE_INOTIFY 1
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <unistd.h>
#endif

namespace {

// Block size for whole-file scans. Large enough that the per-read overhead
// disappears, small enough to stay out of the way in memory.
constexpr size_t kSearchBlock = 1u << 16;

} // namespace

Buffer::Buffer(const std::string &file, std::function<void()> rcb, size_t chunk)
    : chunk_size_(chunk > 0 ? chunk : 1), filename_(file),
      render_callback_(std::move(rcb)) {
  std::error_code ec;
  if (!std::filesystem::exists(filename_, ec) || ec) {
    throw std::runtime_error("no such file: " + filename_);
  }
  if (!std::filesystem::is_regular_file(filename_, ec) || ec) {
    throw std::runtime_error("not a regular file: " + filename_);
  }

  std::ifstream probe(filename_, std::ios::binary);
  if (!probe) {
    throw std::runtime_error("cannot open file: " + filename_);
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    refreshFileSizeLocked();
    loadChunkLocked(0);
  }

  last_write_time_ = std::filesystem::last_write_time(filename_, ec);
  if (ec) {
    last_write_time_ = std::filesystem::file_time_type::min();
  }

#if defined(HEXTUI_HAVE_INOTIFY)
  // Created before the thread starts so the destructor can always signal it.
  wake_fd_ = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
#endif

  // Launch the file-watcher thread only once the state above is consistent.
  watcher_thread_ = std::thread([this] { watchFileChanges(); });
}

Buffer::~Buffer() {
  {
    std::lock_guard<std::mutex> lock(wake_mutex_);
    running_ = false;
  }
  wake_cv_.notify_all();

#if defined(HEXTUI_HAVE_INOTIFY)
  if (wake_fd_ >= 0) {
    const uint64_t one = 1;
    // Interrupts the watcher's poll(); a failed write only costs us the
    // 500ms timeout, so the result is deliberately not acted upon.
    [[maybe_unused]] ssize_t written = ::write(wake_fd_, &one, sizeof(one));
  }
#endif

  if (watcher_thread_.joinable())
    watcher_thread_.join();

#if defined(HEXTUI_HAVE_INOTIFY)
  if (wake_fd_ >= 0) {
    ::close(wake_fd_);
    wake_fd_ = -1;
  }
#endif
}

void Buffer::refreshFileSizeLocked() {
  std::error_code ec;
  auto size = std::filesystem::file_size(filename_, ec);
  file_size_ = ec ? 0 : static_cast<size_t>(size);
}

size_t Buffer::fileSize() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return file_size_;
}

size_t Buffer::getAbsoluteCursor() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return absolute_cursor_;
}

size_t Buffer::chunkSize() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return chunk_size_;
}

void Buffer::setChunkSize(size_t chunk) {
  std::lock_guard<std::mutex> lock(mutex_);
  chunk = std::max<size_t>(chunk, 1);
  if (chunk == chunk_size_) {
    return;
  }
  chunk_size_ = chunk;
  checkChunksLocked(absolute_cursor_, /*force=*/true);
}

bool Buffer::byteAt(size_t abs_pos, uint8_t &out) const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (abs_pos >= file_size_ || abs_pos < chunk_offset_) {
    return false;
  }
  size_t local = abs_pos - chunk_offset_;
  if (local >= data_.size()) {
    return false;
  }
  out = data_[local];
  return true;
}

bool Buffer::readAt(size_t abs_pos, void *dst, size_t n) const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (n == 0 || abs_pos < chunk_offset_) {
    return false;
  }
  // Must fit inside the file *and* inside the window currently in memory.
  if (abs_pos > file_size_ || file_size_ - abs_pos < n) {
    return false;
  }
  size_t local = abs_pos - chunk_offset_;
  if (local > data_.size() || data_.size() - local < n) {
    return false;
  }
  std::memcpy(dst, data_.data() + local, n);
  return true;
}

size_t Buffer::whichChunkAreWeLocked(size_t position) const {
  return chunk_size_ > 0 ? position / chunk_size_ : 0;
}

void Buffer::loadChunkLocked(size_t chunk) {
  size_t offset = (chunk > 1) ? (chunk - 1) * chunk_size_ : 0;

  std::ifstream file(filename_, std::ios::binary);
  if (!file) {
    data_.clear();
    chunk_offset_ = 0;
    return;
  }

  file.seekg(static_cast<std::streamoff>(offset));
  if (!file) {
    data_.clear();
    chunk_offset_ = 0;
    return;
  }

  // Load THREE chunks: previous, current, next (for smooth transitions).
  size_t total_size = chunk_size_ * 3;
  data_.resize(total_size);
  file.read(reinterpret_cast<char *>(data_.data()),
            static_cast<std::streamsize>(total_size));
  data_.resize(static_cast<size_t>(file.gcount())); // Actual read size
  chunk_offset_ = offset;
}

void Buffer::checkChunksLocked(size_t new_position, bool force) {
  if (file_size_ == 0) {
    // Nothing to show; keep the window empty rather than underflowing below.
    if (force) {
      loadChunkLocked(0);
    }
    current_chunk_ = 0;
    return;
  }

  if (new_position >= file_size_) {
    new_position = file_size_ - 1;
  }

  auto chunk = whichChunkAreWeLocked(new_position);
  if (chunk != current_chunk_ || force) {
    current_chunk_ = chunk;
    loadChunkLocked(chunk);
  }
}

void Buffer::moveLeft(size_t amount) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (absolute_cursor_ >= amount) {
    absolute_cursor_ -= amount;
  } else {
    absolute_cursor_ = 0; // Prevent negative cursor
  }
  checkChunksLocked(absolute_cursor_);
}

void Buffer::moveRight(size_t amount) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (file_size_ == 0) {
    absolute_cursor_ = 0;
    return;
  }
  size_t last = file_size_ - 1;
  // Guard the addition itself: `amount` is user-supplied and can be huge.
  if (amount > last || absolute_cursor_ > last - amount) {
    absolute_cursor_ = last; // Prevent going beyond EOF
  } else {
    absolute_cursor_ += amount;
  }
  checkChunksLocked(absolute_cursor_);
}

void Buffer::moveTo(size_t position) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (file_size_ == 0) {
    absolute_cursor_ = 0;
    return;
  }
  absolute_cursor_ = std::min(position, file_size_ - 1);
  checkChunksLocked(absolute_cursor_);
}

void Buffer::goHome() {
  std::lock_guard<std::mutex> lock(mutex_);
  absolute_cursor_ = 0;
  checkChunksLocked(absolute_cursor_);
}

void Buffer::goEnd() {
  std::lock_guard<std::mutex> lock(mutex_);
  absolute_cursor_ = file_size_ > 0 ? file_size_ - 1 : 0;
  checkChunksLocked(absolute_cursor_);
}

void Buffer::reload() {
  std::lock_guard<std::mutex> lock(mutex_);
  refreshFileSizeLocked();
  if (file_size_ > 0 && absolute_cursor_ >= file_size_) {
    absolute_cursor_ = file_size_ - 1; // The file may have shrunk.
  }
  checkChunksLocked(absolute_cursor_, /*force=*/true);
}

// --------------------------------------------------------------------------
// Search
// --------------------------------------------------------------------------

bool Buffer::scanForward(size_t begin, size_t end, const SearchPattern &pattern,
                         size_t &out) const {
  const size_t size = fileSize();
  const size_t width = pattern.size();
  if (width == 0 || size < width) {
    return false;
  }

  // A match starting later than this would run past EOF.
  const size_t limit = std::min(end, size - width + 1);
  if (begin >= limit) {
    return false;
  }

  std::ifstream file(filename_, std::ios::binary);
  if (!file) {
    return false;
  }

  std::vector<uint8_t> block;
  size_t pos = begin;
  while (pos < limit) {
    const size_t want = std::min(kSearchBlock, size - pos);
    block.resize(want);
    file.seekg(static_cast<std::streamoff>(pos));
    file.read(reinterpret_cast<char *>(block.data()),
              static_cast<std::streamsize>(want));
    const size_t got = static_cast<size_t>(file.gcount());
    if (got < width) {
      return false;
    }

    for (size_t i = 0; i + width <= got; ++i) {
      if (pos + i >= limit) {
        return false;
      }
      if (pattern.matches_at(block.data() + i)) {
        out = pos + i;
        return true;
      }
    }

    if (pos + got >= size) {
      return false;
    }
    // Overlap by width-1 so a match straddling the block boundary is seen.
    pos += got - (width - 1);
    file.clear();
  }
  return false;
}

bool Buffer::scanBackward(size_t begin, size_t end,
                          const SearchPattern &pattern, size_t &out) const {
  const size_t size = fileSize();
  const size_t width = pattern.size();
  if (width == 0 || size < width) {
    return false;
  }

  const size_t limit = std::min(end, size - width + 1);
  if (begin >= limit) {
    return false;
  }

  std::ifstream file(filename_, std::ios::binary);
  if (!file) {
    return false;
  }

  std::vector<uint8_t> block;
  size_t hi = limit; // Exclusive upper bound on the match start.
  while (hi > begin) {
    const size_t span = std::min(kSearchBlock, hi - begin);
    const size_t lo = hi - span;
    // Read the starts in [lo, hi) plus the tail the last one needs.
    const size_t want = std::min(span + width - 1, size - lo);

    block.resize(want);
    file.seekg(static_cast<std::streamoff>(lo));
    file.read(reinterpret_cast<char *>(block.data()),
              static_cast<std::streamsize>(want));
    const size_t got = static_cast<size_t>(file.gcount());

    for (size_t i = span; i-- > 0;) {
      if (i + width > got) {
        continue;
      }
      if (pattern.matches_at(block.data() + i)) {
        out = lo + i;
        return true;
      }
    }

    hi = lo;
    file.clear();
  }
  return false;
}

// A regex is run over one block at a time, exactly as the literal scan is.
// The blocks overlap by the engine's maximum match length, and a hit is only
// accepted if it started early enough in the block to have had that much room
// to grow -- otherwise a match would be reported or missed depending on where
// a block boundary happened to fall.
bool Buffer::scanForwardRegex(size_t begin, size_t end,
                              const SearchPattern &pattern,
                              size_t &out) const {
  const size_t size = fileSize();
  if (size == 0 || begin >= end) {
    return false;
  }
  const size_t limit = std::min(end, size);
  const size_t overlap = pattern.maxWidth();

  std::ifstream file(filename_, std::ios::binary);
  if (!file) {
    return false;
  }

  std::vector<uint8_t> block;
  size_t pos = begin;
  while (pos < limit) {
    const size_t want = std::min(kSearchBlock + overlap, size - pos);
    block.resize(want);
    file.seekg(static_cast<std::streamoff>(pos));
    file.read(reinterpret_cast<char *>(block.data()),
              static_cast<std::streamsize>(want));
    const size_t got = static_cast<size_t>(file.gcount());
    if (got == 0) {
      return false;
    }

    const bool reaches_eof = pos + got >= size;
    // Starts at or past this point may have been cut short by the block end.
    const size_t usable = reaches_eof ? got : (got > overlap ? got - overlap : 0);

    size_t match_begin = 0, match_end = 0;
    if (pattern.regex->search(block.data(), got, 0, pos == 0, reaches_eof,
                              match_begin, match_end)) {
      const size_t absolute = pos + match_begin;
      if (absolute < limit && (match_begin < usable || reaches_eof)) {
        out = absolute;
        return true;
      }
    }

    if (reaches_eof || usable == 0) {
      return false;
    }
    pos += usable;
    file.clear();
  }
  return false;
}

bool Buffer::scanBackwardRegex(size_t begin, size_t end,
                               const SearchPattern &pattern,
                               size_t &out) const {
  // Walk forward keeping the last hit. Scanning a regex from the far end is
  // not possible -- matches are defined left to right -- and one forward pass
  // costs the same as the forward search does.
  bool found = false;
  size_t at = begin;
  size_t hit = 0;
  while (at < end && scanForwardRegex(at, end, pattern, hit)) {
    found = true;
    out = hit;
    at = hit + 1; // Overlapping matches still each count as a place to stop.
  }
  return found;
}

bool Buffer::findNext(size_t from, const SearchPattern &pattern,
                      size_t &out) const {
  const size_t size = fileSize();
  if (!pattern.valid() || size == 0) {
    return false;
  }
  const size_t start = (from + 1 < size) ? from + 1 : 0;

  if (pattern.isRegex()) {
    if (scanForwardRegex(start, size, pattern, out)) {
      return true;
    }
    return scanForwardRegex(0, start, pattern, out); // Wrap.
  }

  if (pattern.size() > size) {
    return false;
  }
  if (scanForward(start, size, pattern, out)) {
    return true;
  }
  return scanForward(0, start, pattern, out); // Wrap.
}

bool Buffer::findPrev(size_t from, const SearchPattern &pattern,
                      size_t &out) const {
  const size_t size = fileSize();
  if (!pattern.valid() || size == 0) {
    return false;
  }

  if (pattern.isRegex()) {
    if (scanBackwardRegex(0, from, pattern, out)) {
      return true;
    }
    return scanBackwardRegex(from, size, pattern, out); // Wrap.
  }

  if (pattern.size() > size) {
    return false;
  }
  if (scanBackward(0, from, pattern, out)) {
    return true;
  }
  return scanBackward(from, size, pattern, out); // Wrap.
}

std::vector<ByteRange> Buffer::matchesInWindow(
    size_t start, size_t length, const SearchPattern &pattern) const {
  std::vector<ByteRange> found;
  if (!pattern.valid() || length == 0) {
    return found;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  const size_t window_end = chunk_offset_ + data_.size();
  const size_t last = start + length; // Exclusive.

  if (pattern.isRegex()) {
    // Only what is resident, and only whole matches inside it: this runs once
    // per frame and must not read the disk. A match reaching past the window
    // is tinted as far as the window goes, which is all that can be drawn.
    size_t at = (start > chunk_offset_) ? start - chunk_offset_ : 0;
    const bool window_at_start = chunk_offset_ == 0;
    const bool window_at_eof = window_end >= file_size_;
    while (at < data_.size()) {
      size_t match_begin = 0, match_end = 0;
      if (!pattern.regex->search(data_.data(), data_.size(), at,
                                 window_at_start, window_at_eof, match_begin,
                                 match_end)) {
        break;
      }
      const size_t absolute = chunk_offset_ + match_begin;
      if (absolute >= last) {
        break;
      }
      found.push_back({absolute, chunk_offset_ + match_end});
      // An empty match would otherwise spin here forever.
      at = match_end > match_begin ? match_end : match_begin + 1;
    }
    return found;
  }

  const size_t width = pattern.size();
  if (width == 0 || data_.size() < width) {
    return found;
  }

  // A match beginning before the viewport can still colour bytes inside it.
  const size_t first =
      (start > width - 1) ? std::max(chunk_offset_, start - (width - 1))
                          : chunk_offset_;

  for (size_t pos = first; pos < last; ++pos) {
    if (pos + width > window_end) {
      break;
    }
    if (pattern.matches_at(data_.data() + (pos - chunk_offset_))) {
      found.push_back({pos, pos + width});
    }
  }
  return found;
}

std::vector<uint8_t> Buffer::readRange(size_t start, size_t length) const {
  std::vector<uint8_t> out;

  const size_t size = fileSize();
  if (start >= size || length == 0) {
    return out;
  }
  const size_t want = std::min(length, size - start);

  std::ifstream file(filename_, std::ios::binary);
  if (!file) {
    return out;
  }
  file.seekg(static_cast<std::streamoff>(start));
  if (!file) {
    return out;
  }

  out.resize(want);
  file.read(reinterpret_cast<char *>(out.data()),
            static_cast<std::streamsize>(want));
  out.resize(static_cast<size_t>(file.gcount()));
  return out;
}

BlockReader Buffer::blockReader() const {
  // Shared rather than moved into the lambda so the result stays copyable,
  // which is what std::function requires of what it holds.
  auto stream = std::make_shared<std::ifstream>(filename_, std::ios::binary);
  const size_t size = fileSize();

  return [stream, size](size_t offset, uint8_t *dst, size_t n) -> size_t {
    if (dst == nullptr || n == 0 || offset >= size || !stream->good()) {
      return 0;
    }
    const size_t want = std::min(n, size - offset);
    stream->seekg(static_cast<std::streamoff>(offset));
    if (!stream->good()) {
      stream->clear();
      return 0;
    }
    stream->read(reinterpret_cast<char *>(dst),
                 static_cast<std::streamsize>(want));
    const size_t got = static_cast<size_t>(stream->gcount());
    // A short read sets eofbit, which would poison every later seek.
    stream->clear();
    return got;
  };
}

size_t Buffer::copyFromWindow(size_t start, size_t length, uint8_t *dst) const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (dst == nullptr || length == 0 || start < chunk_offset_) {
    return 0;
  }
  if (start >= file_size_) {
    return 0;
  }

  const size_t local = start - chunk_offset_;
  if (local >= data_.size()) {
    return 0;
  }

  const size_t available =
      std::min({length, data_.size() - local, file_size_ - start});
  std::memcpy(dst, data_.data() + local, available);
  return available;
}

// --------------------------------------------------------------------------
// Watching
// --------------------------------------------------------------------------

bool Buffer::consumeFileChange() {
  std::error_code ec;
  auto current = std::filesystem::last_write_time(filename_, ec);
  if (ec) {
    return false; // File might be temporarily unavailable.
  }
  if (current == last_write_time_) {
    return false;
  }
  last_write_time_ = current;
  return true;
}

void Buffer::notifyChanged() {
  reload(); // Also refreshes file_size_, which the change may have altered.
  if (render_callback_) {
    render_callback_();
  }
}

#if defined(HEXTUI_HAVE_INOTIFY)

void Buffer::watchFileChanges() {
  const int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
  if (fd < 0) {
    // Fall through to the portable path below rather than giving up.
    using namespace std::chrono_literals;
    while (true) {
      std::unique_lock<std::mutex> lock(wake_mutex_);
      if (wake_cv_.wait_for(lock, 500ms, [this] { return !running_; })) {
        return;
      }
      lock.unlock();
      if (consumeFileChange()) {
        notifyChanged();
      }
    }
  }

  // IN_MODIFY catches ordinary writes; the MOVE/DELETE events catch the
  // write-to-temp-and-rename that most editors do, after which the watch is
  // stale and has to be re-established against the new inode.
  const uint32_t mask = IN_MODIFY | IN_CLOSE_WRITE | IN_ATTRIB | IN_MOVE_SELF |
                        IN_DELETE_SELF;
  int watch = inotify_add_watch(fd, filename_.c_str(), mask);

  char events[4096]
      __attribute__((aligned(__alignof__(struct inotify_event))));

  while (running_) {
    struct pollfd pfds[2];
    pfds[0].fd = fd;
    pfds[0].events = POLLIN;
    pfds[0].revents = 0;
    pfds[1].fd = wake_fd_;
    pfds[1].events = POLLIN;
    pfds[1].revents = 0;

    // The timeout is a safety net: it re-establishes a lost watch and catches
    // anything inotify missed, so correctness never depends on the events
    // alone. Waking on wake_fd_ is what makes quitting immediate.
    const int ready = ::poll(pfds, wake_fd_ >= 0 ? 2 : 1, 500);
    if (!running_) {
      break;
    }

    if (ready > 0 && (pfds[0].revents & POLLIN)) {
      while (::read(fd, events, sizeof(events)) > 0) {
        // Contents are irrelevant: any event means "re-check the file".
      }
    }

    if (watch < 0) {
      watch = inotify_add_watch(fd, filename_.c_str(), mask);
    }

    if (consumeFileChange()) {
      notifyChanged();
      // A rename over the file invalidates the watch descriptor silently.
      inotify_rm_watch(fd, watch);
      watch = inotify_add_watch(fd, filename_.c_str(), mask);
    }
  }

  if (watch >= 0) {
    inotify_rm_watch(fd, watch);
  }
  ::close(fd);
}

#else

void Buffer::watchFileChanges() {
  using namespace std::chrono_literals;

  while (true) {
    {
      // Poll every 500ms, but return immediately when the destructor asks.
      std::unique_lock<std::mutex> lock(wake_mutex_);
      if (wake_cv_.wait_for(lock, 500ms, [this] { return !running_; })) {
        return;
      }
    }

    if (consumeFileChange()) {
      notifyChanged();
    }
  }
}

#endif
