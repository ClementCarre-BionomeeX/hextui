#include "test_harness.h"

std::vector<TestCase> &test_registry() {
  static std::vector<TestCase> registry;
  return registry;
}

int &failure_count() {
  static int failures = 0;
  return failures;
}

int main() {
  int failed_cases = 0;

  for (auto &test : test_registry()) {
    const int before = failure_count();
    std::cout << "RUN  " << test.name << "\n";
    try {
      test.body();
    } catch (const std::exception &e) {
      ++failure_count();
      std::cerr << "  FAIL unexpected exception: " << e.what() << "\n";
    }
    if (failure_count() > before) {
      ++failed_cases;
    }
  }

  std::cout << "\n"
            << test_registry().size() - failed_cases << "/"
            << test_registry().size() << " cases passed\n";
  return failed_cases == 0 ? 0 : 1;
}
