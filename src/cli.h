#pragma once

#include <string>

// The command line.
//
// Kept out of main() so it can be tested: argument handling is exactly the
// sort of thing that grows a wrong branch quietly, and a hex viewer that
// opens the wrong file because it misread a flag is worse than one that
// refuses to start.
struct Options {
  enum class Action {
    Run,
    Help,     // --help, and the no-arguments case
    Version,  // --version
    Man,      // --man
  };

  Action action = Action::Run;

  std::string file;    // The file to open. "-" means standard input.
  std::string compare; // Optional second file to diff against.
  std::string ksy;     // Optional Kaitai schema to apply.

  // Set when the arguments do not make sense. `error` says why; an empty
  // `error` with Help means the user asked for it rather than got it wrong.
  bool failed = false;
  std::string error;
};

// Never throws, never writes to a stream: it returns what it understood, and
// the caller decides what to print.
Options parse_arguments(int argc, const char *const *argv);
