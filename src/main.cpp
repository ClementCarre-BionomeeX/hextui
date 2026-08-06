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
      << "Usage: " << program << " <binary file>\n"
      << "\n"
      << "A vim-flavoured terminal hex viewer. Version " HEXTUI_VERSION ".\n"
      << "\n"
      << "Keys:\n"
      << "  h / l, Left / Right   move one byte\n"
      << "  j / k, Down / Up      move one row\n"
      << "  w / b                 next / previous word start\n"
      << "  e                     end of word\n"
      << "  Home / End            start / end of file\n"
      << "  <n><key>              repeat: 12l moves 12 bytes right\n"
      << "  + / -                 add / remove a column\n"
      << "  Alt + / Alt -         grow / shrink the word size\n"
      << "  r                     reload the file\n"
      << "  q                     quit\n"
      << "\n"
      << "Other options:\n"
      << "  -h, --help            show this help\n"
      << "  -V, --version         show the version\n"
      << "\n"
      << "The file is watched: external writes refresh the view.\n";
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

  try {
    auto screen = ScreenInteractive::Fullscreen();
    auto viewer = std::make_shared<HexViewer>(arg, screen);
    viewer->run();
  } catch (const std::exception &e) {
    // Reaching the terminal in a sane state matters more than the stack trace:
    // an uncaught throw here would leave the tty in raw mode.
    std::cerr << "hextui: " << e.what() << "\n";
    return 1;
  }

  return 0;
}
