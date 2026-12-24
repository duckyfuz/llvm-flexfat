// REQUIRES: tbi
// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

int main() {
  char *p = allocate(23);
  char *neighbor = allocate(23);
  assert(tag(p) == 0 && tag(neighbor) == 0);
  assert(tag((void *)__flexfat_get_base(address(p + 2))) == tag(p));
  for (unsigned generation = 1; generation <= 256; ++generation) {
    free(p);
    char *q = allocate(23);
    assert(untag(q) == untag(p));
    assert(tag(q) == generation % 256);
    *q = 1;
    p = q;
  }
  assert(tag(neighbor) == 0);
  *neighbor = 1;
}
