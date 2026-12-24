// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

int main() {
  char *p = allocate(64);
  free(p + opaque(8));
  assert(untag(allocate(64)) == untag(p));
}
