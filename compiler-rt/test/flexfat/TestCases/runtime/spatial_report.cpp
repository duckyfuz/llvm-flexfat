// RUN: %clangxx_flexfat %s -o %t && env FLEXFAT_OPTIONS=symbolize=1 not %run %t 2>&1 | FileCheck %s

#include "../flexfat_test.h"

int main() {
  volatile char *p = allocate(15);
  p[opaque(17)] = 1;
}
// CHECK: FLEXFAT ERROR: out-of-bounds error detected!
// CHECK: operation = write
// CHECK: size      = 15
// CHECK: overflow  = +2
// CHECK: in main
