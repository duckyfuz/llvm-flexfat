// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

static char global[16];

int main() {
  char stack[16] = {};
  (void)((volatile char *)opaque(stack))[16];
  (void)((volatile char *)opaque(global))[16];
}
