#pragma once

// A deliberately tiny test harness: the project has no test dependency and
// these cases do not need one.

#include <functional>
#include <iostream>
#include <string>
#include <vector>

struct TestCase {
  std::string name;
  std::function<void()> body;
};

std::vector<TestCase> &test_registry();
int &failure_count();

struct TestRegistrar {
  TestRegistrar(const std::string &name, std::function<void()> body) {
    test_registry().push_back({name, std::move(body)});
  }
};

#define TEST(name)                                                             \
  static void name();                                                          \
  static TestRegistrar registrar_##name(#name, name);                          \
  static void name()

#define CHECK(expr)                                                            \
  do {                                                                         \
    if (!(expr)) {                                                             \
      ++failure_count();                                                       \
      std::cerr << "  FAIL " << __FILE__ << ":" << __LINE__ << ": " << #expr   \
                << "\n";                                                       \
    }                                                                          \
  } while (0)

#define CHECK_EQ(a, b)                                                         \
  do {                                                                         \
    auto lhs_ = (a);                                                           \
    auto rhs_ = (b);                                                           \
    if (!(lhs_ == rhs_)) {                                                     \
      ++failure_count();                                                       \
      std::cerr << "  FAIL " << __FILE__ << ":" << __LINE__ << ": " << #a      \
                << " == " << #b << " (got " << lhs_ << " vs " << rhs_          \
                << ")\n";                                                      \
    }                                                                          \
  } while (0)
