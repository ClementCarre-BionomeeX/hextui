#include "cli.h"

#include <vector>

namespace {

Options fail(Options options, const std::string &message) {
  options.failed = true;
  options.error = message;
  return options;
}

// True for something that should be read as an option rather than a file
// name. A lone "-" is the standard-input file, not a flag.
bool is_option(const std::string &argument) {
  return argument.size() > 1 && argument[0] == '-';
}

} // namespace

Options parse_arguments(int argc, const char *const *argv) {
  Options options;

  std::vector<std::string> positional;
  bool options_ended = false; // Set by "--".

  for (int i = 1; i < argc; ++i) {
    const std::string argument = argv[i] != nullptr ? argv[i] : "";

    if (!options_ended && argument == "--") {
      options_ended = true;
      continue;
    }

    if (!options_ended && is_option(argument)) {
      if (argument == "-h" || argument == "--help") {
        options.action = Options::Action::Help;
        return options;
      }
      if (argument == "-V" || argument == "--version") {
        options.action = Options::Action::Version;
        return options;
      }
      if (argument == "--man") {
        options.action = Options::Action::Man;
        return options;
      }

      // --ksy=<path>, the form that cannot be confused with a file name.
      const std::string with_equals = "--ksy=";
      if (argument.compare(0, with_equals.size(), with_equals) == 0) {
        const std::string value = argument.substr(with_equals.size());
        if (value.empty()) {
          return fail(options, "--ksy needs a file name");
        }
        options.ksy = value;
        continue;
      }

      if (argument == "-k" || argument == "--ksy") {
        if (i + 1 >= argc) {
          return fail(options, argument + " needs a file name");
        }
        const std::string value = argv[i + 1] != nullptr ? argv[i + 1] : "";
        // A flag immediately after -k is far more likely to be a forgotten
        // argument than a schema genuinely called "--version".
        if (is_option(value)) {
          return fail(options,
                      argument + " needs a file name, but was followed by " +
                          value);
        }
        options.ksy = value;
        ++i;
        continue;
      }

      return fail(options, "unknown option: " + argument);
    }

    positional.push_back(argument);
  }

  if (positional.empty()) {
    // Nothing to open. Not an error the user made so much as no request at
    // all, so it shows the usage the same way --help does.
    options.action = Options::Action::Help;
    options.failed = true;
    return options;
  }
  if (positional.size() > 2) {
    return fail(options, "expected at most two files, got " +
                             std::to_string(positional.size()));
  }

  options.file = positional[0];
  if (positional.size() == 2) {
    options.compare = positional[1];
  }
  return options;
}
