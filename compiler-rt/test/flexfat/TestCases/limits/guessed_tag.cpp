// REQUIRES: tbi
// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

int main() {
  char *p = allocate(23);
  (void)*opaque((volatile char *)(untag(p) + 100 * slotSize(p)));

  free(p);
  uintptr_t nextTag = tag(p) + 1;
  (void)*opaque((volatile char *)(untag(p) | nextTag << 56));
}
