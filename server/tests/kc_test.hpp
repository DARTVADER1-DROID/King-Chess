#pragma once
// Tiny dependency-free test harness: TEST(name) { CHECK(...); }
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace kct {

struct Case { const char* name; std::function<void()> fn; };
inline std::vector<Case>& cases() { static std::vector<Case> c; return c; }
inline int& failures() { static int f = 0; return f; }
struct Reg { Reg(const char* n, std::function<void()> f) { cases().push_back({n, std::move(f)}); } };

template <class T> std::string show(const T& v) { std::ostringstream o; o << v; return o.str(); }

inline int runAll(const char* suite) {
  int passed = 0;
  for (auto& c : cases()) {
    int before = failures();
    c.fn();
    if (failures() == before) { ++passed; std::printf("  ok   %s\n", c.name); }
    else std::printf("  FAIL %s\n", c.name);
  }
  std::printf("%s: %d/%zu passed\n", suite, passed, cases().size());
  return failures() == 0 ? 0 : 1;
}

}  // namespace kct

#define TEST(name)                                                   \
  static void kct_##name();                                          \
  static kct::Reg kct_reg_##name(#name, kct_##name);                 \
  static void kct_##name()

#define CHECK(cond)                                                                      \
  do {                                                                                   \
    if (!(cond)) { std::printf("    %s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); ++kct::failures(); } \
  } while (0)

#define CHECK_EQ(a, b)                                                                   \
  do {                                                                                   \
    const auto kct_a = (a); const auto kct_b = (b);  /* by value: never bind a member of a temporary */                                              \
    if (!(kct_a == kct_b)) {                                                             \
      std::printf("    %s:%d: CHECK_EQ(%s, %s) failed: %s vs %s\n", __FILE__, __LINE__, #a, #b, \
                  kct::show(kct_a).c_str(), kct::show(kct_b).c_str());                   \
      ++kct::failures();                                                                 \
    }                                                                                    \
  } while (0)

#define TEST_MAIN(suite) int main() { return kct::runAll(suite); }
