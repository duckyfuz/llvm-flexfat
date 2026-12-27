// RUN: %clangxx_flexfat %s -o %t
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t 2>&1 | FileCheck %s

#include "../flexfat_test.h"

int main() {
  volatile char *p = allocate(17);
  p[opaque(19)] = 1;
}
// CHECK: FLEXFAT ERROR: out-of-bounds error detected!
// CHECK: operation = write
// CHECK: overflow  = +2
// CHECK: in main
