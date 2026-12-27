// A minimal test framework: TEST(name) registers a case, CHECK* report failures with file:line and carry on.
#pragma once

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace check {

struct Case {
  const char *name;
  void (*run)();
  Case *next;
};

inline Case *&cases() {
  static Case *head = nullptr;
  return head;
}

inline int &failures() {
  static int count = 0;
  return count;
}

struct Register {
  Case c;
  Register(const char *name, void (*run)()) : c{name, run, cases()} { cases() = &c; }
};

inline void fail(const char *file, int line, const char *what) {
  std::printf("%s:%d: %s\n", file, line, what);
  failures()++;
}

}  // namespace check

#define TEST(name)                                         \
  static void name();                                      \
  static check::Register name##_registration(#name, name); \
  static void name()

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) check::fail(__FILE__, __LINE__, "CHECK(" #cond ") failed"); \
  } while (0)

#define CHECK_EQ(a, b)                                                                                     \
  do {                                                                                                     \
    const long long va_ = static_cast<long long>(a), vb_ = static_cast<long long>(b);                      \
    if (va_ != vb_) {                                                                                      \
      char msg_[256];                                                                                      \
      std::snprintf(msg_, sizeof msg_, "CHECK_EQ(%s, %s) failed: %lld != %lld", #a, #b, va_, vb_);         \
      check::fail(__FILE__, __LINE__, msg_);                                                               \
    }                                                                                                      \
  } while (0)

#define CHECK_STR(a, b)                                                                                    \
  do {                                                                                                     \
    const std::string sa_ = (a), sb_ = (b);                                                                \
    if (sa_ != sb_) {                                                                                      \
      char msg_[512];                                                                                      \
      std::snprintf(msg_, sizeof msg_, "CHECK_STR(%s, %s) failed: \"%s\" != \"%s\"", #a, #b, sa_.c_str(), \
                    sb_.c_str());                                                                          \
      check::fail(__FILE__, __LINE__, msg_);                                                               \
    }                                                                                                      \
  } while (0)

#define CHECK_NEAR(a, b, eps)                                                                              \
  do {                                                                                                     \
    const double va_ = (a), vb_ = (b);                                                                     \
    if (!(std::fabs(va_ - vb_) <= (eps))) {                                                                \
      char msg_[256];                                                                                      \
      std::snprintf(msg_, sizeof msg_, "CHECK_NEAR(%s, %s) failed: %g != %g", #a, #b, va_, vb_);           \
      check::fail(__FILE__, __LINE__, msg_);                                                               \
    }                                                                                                      \
  } while (0)
