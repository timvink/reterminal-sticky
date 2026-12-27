#include <cstdio>

#include "check.h"

int main() {
  int count = 0;
  for (check::Case *c = check::cases(); c != nullptr; c = c->next, count++) c->run();
  std::printf("%d tests, %d failed checks\n", count, check::failures());
  return check::failures() == 0 ? 0 : 1;
}
