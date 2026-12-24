// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

static char *p;

__attribute__((constructor(101))) static void allocateEarly() {
  p = allocate(31);
  *p = 1;
}

int main() {
  assert(isManaged(p));
  assert(*p == 1);
  free(p);
}
