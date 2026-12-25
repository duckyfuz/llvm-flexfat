// REQUIRES: right-align
// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

int main() {
  volatile char *p = allocate(17);
  assert(slotSize(p) == 32);
  *(p - opaque(1)) = 1;
  *(p - opaque(14)) = 1;
}
