// REQUIRES: tbi
// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

int main() {
  volatile char *stale = allocate(23);
  free((void *)stale);
  char *p = allocate(23);
  while (tag(p) != tag(stale)) {
    free(p);
    p = allocate(23);
  }
  assert(p == stale);
  *stale = 1;
}
