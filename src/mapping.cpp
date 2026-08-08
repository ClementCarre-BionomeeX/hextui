#include "mapping.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>

#if defined(__unix__) || defined(__APPLE__)
#define HEXTUI_HAVE_MMAP 1
#include <csetjmp>
#include <csignal>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#define HEXTUI_HAVE_MMAP 0
#endif

#if HEXTUI_HAVE_MMAP

namespace {

// Per-thread, because the watcher thread and the render thread both read.
// `guarded` says a read is in progress and `jump` is where to land if it
// faults; a SIGBUS anywhere else is a real bug and must still crash.
thread_local sigjmp_buf g_jump;
thread_local volatile sig_atomic_t g_guarded = 0;

struct sigaction g_previous_bus;
bool g_installed = false;

void on_sigbus(int signal_number, siginfo_t *info, void *context) {
  if (g_guarded) {
    // Async-signal-safe: siglongjmp is one of the few things that is, and it
    // is the documented way out of a fault on a mapped file.
    siglongjmp(g_jump, 1);
  }

  // Not one of ours. Hand it back to whatever was there before -- usually the
  // default action, which is a core dump, and that is what should happen.
  if (g_previous_bus.sa_flags & SA_SIGINFO) {
    if (g_previous_bus.sa_sigaction != nullptr) {
      g_previous_bus.sa_sigaction(signal_number, info, context);
      return;
    }
  } else if (g_previous_bus.sa_handler != SIG_DFL &&
             g_previous_bus.sa_handler != SIG_IGN) {
    g_previous_bus.sa_handler(signal_number);
    return;
  }

  // Restore and re-raise, so the process dies the way it would have.
  sigaction(SIGBUS, &g_previous_bus, nullptr);
  raise(signal_number);
}

// Installed on the first successful map and left in place: uninstalling it
// while another thread might be mid-read would reintroduce exactly the crash
// it exists to prevent.
void install_handler() {
  if (g_installed) {
    return;
  }
  struct sigaction action;
  std::memset(&action, 0, sizeof(action));
  action.sa_sigaction = on_sigbus;
  action.sa_flags = SA_SIGINFO | SA_NODEFER;
  sigemptyset(&action.sa_mask);
  if (sigaction(SIGBUS, &action, &g_previous_bus) == 0) {
    g_installed = true;
  }
}

} // namespace

bool FileMapping::supported() { return true; }

bool FileMapping::open(const std::string &path, std::string &error) {
  close();

  if (!enabled()) {
    error = "memory mapping is turned off";
    return false;
  }

  const int fd = ::open(path.c_str(), O_RDONLY);
  if (fd < 0) {
    error = "cannot open " + path;
    return false;
  }

  struct stat info;
  if (::fstat(fd, &info) != 0) {
    ::close(fd);
    error = "cannot stat " + path;
    return false;
  }
  if (!S_ISREG(info.st_mode)) {
    ::close(fd);
    error = "not a regular file";
    return false; // Only regular files can be mapped meaningfully.
  }

  const size_t size = static_cast<size_t>(info.st_size);
  if (size == 0) {
    ::close(fd);
    size_ = 0;
    data_ = nullptr;
    return true; // Nothing to map, and that is not a failure.
  }

  void *address = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
  // The mapping keeps its own reference to the file, so the descriptor has
  // done its job either way.
  ::close(fd);

  if (address == MAP_FAILED) {
    error = "cannot map " + path;
    return false;
  }

  install_handler();

  data_ = static_cast<const uint8_t *>(address);
  size_ = size;

  // The access pattern is a cursor moving around plus whole-file sweeps.
  // This is a hint only; ignoring it costs nothing.
  ::madvise(const_cast<uint8_t *>(data_), size_, MADV_WILLNEED);
  return true;
}

void FileMapping::close() {
  if (data_ != nullptr) {
    ::munmap(const_cast<uint8_t *>(data_), size_);
    data_ = nullptr;
  }
  size_ = 0;
}

size_t FileMapping::read(size_t offset, uint8_t *dst, size_t n) const {
  if (data_ == nullptr || dst == nullptr || offset >= size_ || n == 0) {
    return 0;
  }
  const size_t want = std::min(n, size_ - offset);

  // Everything between here and the reset of `g_guarded` may be abandoned by
  // a siglongjmp out of the handler, so nothing here may own a resource.
  if (sigsetjmp(g_jump, 1) != 0) {
    g_guarded = 0;
    return 0; // The file was shortened underneath us: a short read, not death.
  }

  g_guarded = 1;
  std::memcpy(dst, data_ + offset, want);
  g_guarded = 0;
  return want;
}

#else // No mmap on this platform.

bool FileMapping::supported() { return false; }

bool FileMapping::open(const std::string &, std::string &error) {
  error = "memory mapping is not available on this platform";
  return false;
}

void FileMapping::close() {
  data_ = nullptr;
  size_ = 0;
}

size_t FileMapping::read(size_t, uint8_t *, size_t) const { return 0; }

#endif

FileMapping::~FileMapping() { close(); }

namespace {
// Tri-state: -1 not yet consulted, 0 off, 1 on. The environment is read once,
// so a test that flips it mid-run has to go through setEnabled.
int g_enabled = -1;
} // namespace

void FileMapping::setEnabled(bool enabled) { g_enabled = enabled ? 1 : 0; }

bool FileMapping::enabled() {
  if (g_enabled < 0) {
    const char *off = std::getenv("HEXTUI_NO_MMAP");
    g_enabled = (off != nullptr && *off != '\0' && std::string(off) != "0") ? 0
                                                                            : 1;
  }
  return g_enabled != 0;
}
