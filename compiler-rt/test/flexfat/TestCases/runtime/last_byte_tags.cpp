// REQUIRES: tbi-last-byte
// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

__attribute__((noinline, disable_sanitizer_instrumentation)) static unsigned
storedTag(char *p) {
  return *(volatile unsigned char *)(untag(p) + slotSize(p) - 1);
}

int main() {
  char *p = allocate(15);
  assert(storedTag(p) == tag(p));
  free(p);
  assert(storedTag(p) == tag(p) + 1);
}
