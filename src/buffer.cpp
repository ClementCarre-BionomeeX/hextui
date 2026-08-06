#include "buffer.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <stdexcept>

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

  // Launch the file-watcher thread only once the state above is consistent.
  watcher_thread_ = std::thread([this] { watchFileChanges(); });
}

Buffer::~Buffer() {
  {
    std::lock_guard<std::mutex> lock(wake_mutex_);
    running_ = false;
  }
  wake_cv_.notify_all();
  if (watcher_thread_.joinable())
    watcher_thread_.join();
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

    std::error_code ec;
    auto current_write_time = std::filesystem::last_write_time(filename_, ec);
    if (ec)
      continue; // file might be temporarily unavailable

    if (current_write_time != last_write_time_) {
      last_write_time_ = current_write_time;
      reload(); // Also refreshes file_size_, which the mtime change may alter.
      if (render_callback_) {
        render_callback_();
      }
    }
  }
}
