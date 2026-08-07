#include "spool.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <istream>
#include <sstream>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

SpooledInput::~SpooledInput() {
  if (path_.empty()) {
    return;
  }
  std::error_code code;
  std::filesystem::remove(path_, code); // Best effort: nothing to report to.
}

bool SpooledInput::capture(std::istream &in, std::string &error) {
  std::error_code code;
  const std::filesystem::path directory =
      std::filesystem::temp_directory_path(code);
  if (code) {
    error = "no temporary directory to spool into: " + code.message();
    return false;
  }

  // Unique enough without needing a library: the pid plus a clock reading.
  const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
  std::ostringstream name;
  name << "hextui-stdin-";
#if defined(__unix__) || defined(__APPLE__)
  name << static_cast<long>(::getpid()) << "-";
#endif
  name << now << ".bin";

  const std::filesystem::path target = directory / name.str();

  std::ofstream out(target, std::ios::binary | std::ios::trunc);
  if (!out) {
    error = "cannot create " + target.string();
    return false;
  }

  constexpr size_t kBlock = 1u << 16;
  std::vector<char> block(kBlock);
  size_t total = 0;

  while (in.good()) {
    in.read(block.data(), static_cast<std::streamsize>(block.size()));
    const std::streamsize got = in.gcount();
    if (got <= 0) {
      break;
    }
    out.write(block.data(), got);
    if (!out) {
      error = "failed writing " + target.string();
      std::filesystem::remove(target, code);
      return false;
    }
    total += static_cast<size_t>(got);
  }

  out.close();
  if (!out) {
    error = "failed closing " + target.string();
    std::filesystem::remove(target, code);
    return false;
  }

  path_ = target.string();
  bytes_ = total;
  return true;
}

bool reattach_terminal(std::string &error) {
#if defined(__unix__) || defined(__APPLE__)
  if (::isatty(0) == 1) {
    return true; // Never was a pipe.
  }
  if (std::freopen("/dev/tty", "r", stdin) == nullptr) {
    error = "no controlling terminal: run hextui from a terminal, or give it "
            "a file name instead of a pipe";
    return false;
  }

  // freopen swaps the file behind stdin but leaves std::cin's own state alone,
  // and draining the pipe set eofbit. FTXUI reads the descriptor directly, so
  // this is not what makes the keyboard work -- it was verified to work
  // without it. It is here so that anything later reaching for std::cin finds
  // a stream describing the terminal it now refers to rather than the pipe it
  // used to.
  std::cin.clear();
  return true;
#else
  error = "reading from a pipe is only supported on unix-like systems";
  return false;
#endif
}
