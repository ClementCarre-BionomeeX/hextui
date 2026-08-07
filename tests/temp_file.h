#pragma once

#include <filesystem>
#include <fstream>
#include <string>

#include <unistd.h>

// Writes contents to a uniquely named file that removes itself on scope exit.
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
