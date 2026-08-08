#include <ftxui/component/component_base.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include <exception>
#include <iostream>
#include <memory>
#include <string>

#include "cli.h"
#include "config.h"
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
      : model(filename, screen), controller(model), view(model) {
    // `:export` needs a frame to write out. This is the only thing that owns
    // both halves, so it is the only thing that can join them.
    controller.setFrameSource([this] { return view.render(); });
  }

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

  void applyConfig(const Config &config) { model.applyConfig(config); }

  // Applies a Kaitai schema, overriding whatever was detected. Throws with
  // the reason if it cannot be read or describes nothing in this file.
  void applySchema(const std::string &path) {
    std::string error;
    if (!model.applyKsyFile(path, error)) {
      throw std::runtime_error(error);
    }
    model.side_pane = SidePane::Structure;
  }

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
      << "Usage: " << program
      << " [options] <binary file> [file to compare against]\n"
      << "\n"
      << "A vim-flavoured terminal hex viewer. Version " HEXTUI_VERSION ".\n"
      << "\n"
      // Same table the `?` overlay draws, so the two cannot drift apart.
      << keymap_to_text()
      << "\n"
      << "Options:\n"
      << "  -k, --ksy <file>      apply a Kaitai Struct schema to the file\n"
      << "  -h, --help            show this help\n"
      << "  -V, --version         show the version\n"
      << "      --man             write the manual page to standard output\n"
      << "\n"
      << "A schema given with --ksy overrides the built-in parsers and the\n"
      << "search path, and hextui refuses to start if it does not fit the\n"
      << "file -- you asked for that schema, so a silent fallback would be\n"
      << "the wrong answer.\n"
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
  const Options options = parse_arguments(argc, argv);

  if (options.failed && !options.error.empty()) {
    std::cerr << "hextui: " << options.error << "\n"
              << "Try 'hextui --help'.\n";
    return 1;
  }

  switch (options.action) {
  case Options::Action::Help:
    print_usage(argv[0]);
    // No arguments at all is a usage error; --help is not.
    return options.failed ? 1 : 0;
  case Options::Action::Version:
    std::cout << "hextui " HEXTUI_VERSION "\n";
    return 0;
  case Options::Action::Man:
    // Generated from the same key table as --help and `?`, so the manual
    // cannot describe a binding the program does not have.
    std::cout << manpage(HEXTUI_VERSION);
    return 0;
  case Options::Action::Run:
    break;
  }

  // Read before anything opens a file: the config may say where schemas and
  // notes live, and both are consulted while the model is being built.
  Config config;
  load_config_file(config_path(), config);
  if (!config.formats_dir.empty()) {
    set_formats_directory(config.formats_dir);
  }
  if (!config.notes_dir.empty()) {
    set_notes_directory(config.notes_dir);
  }
  // Before any Buffer exists, since that is what decides how a file is read.
  // HEXTUI_NO_MMAP still wins, as with the directories above.
  if (!config.mmap) {
    FileMapping::setEnabled(false);
  }

  try {
    // A pipe cannot be seeked, so `-` is spooled to a temporary file first.
    // The spool has to outlive the viewer: it owns the file being read.
    SpooledInput spool;
    std::string path = options.file;
    std::string display = options.file;

    if (options.file == "-") {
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
    viewer->applyConfig(config);
    viewer->setDisplayName(display);
    if (!options.compare.empty()) {
      viewer->compareWith(options.compare);
    }
    if (!options.ksy.empty()) {
      // A schema given on the command line was asked for explicitly, so
      // failing to apply it is a startup error rather than something to
      // shrug off and open the file anyway.
      viewer->applySchema(options.ksy);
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
