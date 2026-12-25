// UNSUPPORTED: tbi
// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

int main() {
  volatile char *p = allocate(23);
  free((void *)p);
  (void)*p;
  *p = 1;
  free((void *)opaque(p));
  assert(allocate(23) == allocate(23));
}
