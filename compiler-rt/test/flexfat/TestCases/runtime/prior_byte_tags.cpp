// REQUIRES: tbi-prior-byte
// RUN: %clangxx_flexfat %flexfat_config_flags -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat %flexfat_config_flags -O2 %s -o %t && %run %t

#include "../flexfat_test.h"
#include "flexfat/flexfat_config.h"

using namespace __flexfat;

__attribute__((noinline, disable_sanitizer_instrumentation)) static unsigned
storedTag(char *p) {
  return *(volatile unsigned char *)(untag(p) - 1);
}

int main() {
  char *p = allocate(15);
  uintptr_t region = GetRegionStart(GetRegionIndex(untag(p)));
  assert(untag(p) >= region + slotSize(p));
  assert(storedTag(p) == tag(p));
  free(p);
  assert(storedTag(p) == tag(p) + 1);
}
