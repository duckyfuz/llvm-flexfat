// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

struct __attribute__((packed)) Unaligned {
  uint64_t value;
};

int main() {
  char *p = allocate(15);
  (void)((volatile Unaligned *)(p + 12))->value;
}
