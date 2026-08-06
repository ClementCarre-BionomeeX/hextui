#include "clipboard.h"
#include "export.h"

#include <cstdio>

bool copy_to_clipboard(const std::string &payload, std::string &error) {
  if (payload.empty()) {
    error = "nothing to copy";
    return false;
  }
  if (payload.size() > kClipboardLimit) {
    error = "selection too large for the clipboard; use :w instead";
    return false;
  }

  const std::string encoded = base64_encode(
      reinterpret_cast<const unsigned char *>(payload.data()), payload.size());

  std::FILE *tty = std::fopen("/dev/tty", "w");
  if (tty == nullptr) {
    error = "no terminal to copy through";
    return false;
  }

  // OSC 52: ESC ] 52 ; c ; <base64> BEL
  const int written =
      std::fprintf(tty, "\033]52;c;%s\a", encoded.c_str());
  std::fflush(tty);
  std::fclose(tty);

  if (written < 0) {
    error = "the terminal refused the clipboard sequence";
    return false;
  }
  return true;
}
