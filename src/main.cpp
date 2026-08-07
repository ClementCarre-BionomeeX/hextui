#include <ftxui/component/component_base.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include <exception>
#include <iostream>
#include <memory>
#include <string>

#include "hex_controller.h"
#include "hex_model.h"
#include "hex_view.h"
#include "keymap.h"
#include "spool.h"

using namespace ftxui;

class HexViewer : public ComponentBase,
                  public std::enable_shared_from_this<HexViewer> {
private:
  HexModel model;
  HexController controller;
  HexView view;

public:
  HexViewer(const std::string &filename, ScreenInteractive &screen)
      : model(filename, screen), controller(model), view(model) {}

  // Throws if the second file cannot be read, which main() reports like any
  // other startup failure.
  void compareWith(const std::string &other) {
    std::string error;
    if (!model.openOther(other, error)) {
      throw std::runtime_error(error);
    }
  }

  // What the title bar calls the file. Differs from the path when the bytes
  // came down a pipe and the path is a temporary spool.
  void setDisplayName(const std::string &name) { model.display_name = name; }

  void run() { model.screen.Loop(shared_from_this()); }

  // FTXUI >= 6 renders through OnRender(); Render() is non-virtual there.
  Element OnRender() override { return view.render(); }

  bool OnEvent(Event event) override { return controller.processEvent(event); }
};

#ifndef HEXTUI_VERSION
#define HEXTUI_VERSION "unknown"
#endif

namespace {

void print_usage(const char *program) {
  std::cout
      << "Usage: " << program << " <binary file> [file to compare against]\n"
      << "\n"
      << "A vim-flavoured terminal hex viewer. Version " HEXTUI_VERSION ".\n"
      << "\n"
      // Same table the `?` overlay draws, so the two cannot drift apart.
      << keymap_to_text()
      << "\n"
      << "Options:\n"
      << "  -h, --help            show this help\n"
      << "  -V, --version         show the version\n"
      << "\n"
      << "Search accepts hex bytes (de ad be ef), wildcards (4f ?? 4f), or\n"
      << "quoted text (\"PNG\").\n"
      << "\n"
      << "The file is watched: external writes refresh the view.\n"
      << "\n"
      << "Given a second file, hextui compares the two: differing bytes are\n"
      << "highlighted and d / D step between them.\n";
}

} // namespace

int main(int argc, char *argv[]) {
  if (argc < 2) {
    print_usage(argv[0]);
    return 1;
  }

  const std::string arg = argv[1];
  if (arg == "-h" || arg == "--help") {
    print_usage(argv[0]);
    return 0;
  }
  if (arg == "-V" || arg == "--version") {
    std::cout << "hextui " HEXTUI_VERSION "\n";
    return 0;
  }

  if (arg == "--man") {
    // Generated from the same key table as --help and `?`, so the manual
    // cannot describe a binding the program does not have.
    std::cout << manpage(HEXTUI_VERSION);
    return 0;
  }

  try {
    // A pipe cannot be seeked, so `-` is spooled to a temporary file first.
    // The spool has to outlive the viewer: it owns the file being read.
    SpooledInput spool;
    std::string path = arg;
    std::string display = arg;

    if (arg == "-") {
      std::string error;
      if (!spool.capture(std::cin, error)) {
        std::cerr << "hextui: " << error << "\n";
        return 1;
      }
      if (!reattach_terminal(error)) {
        std::cerr << "hextui: " << error << "\n";
        return 1;
      }
      path = spool.path();
      display = "(standard input)";
    }

    auto screen = ScreenInteractive::Fullscreen();
    auto viewer = std::make_shared<HexViewer>(path, screen);
    viewer->setDisplayName(display);
    if (argc > 2) {
      viewer->compareWith(argv[2]);
    }
    viewer->run();
  } catch (const std::exception &e) {
    // Reaching the terminal in a sane state matters more than the stack trace:
    // an uncaught throw here would leave the tty in raw mode.
    std::cerr << "hextui: " << e.what() << "\n";
    return 1;
  }

  return 0;
}
