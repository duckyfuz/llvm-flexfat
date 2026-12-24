// RUN: %clangxx_flexfat -O0 %s -o %t && not %run %t 2>&1 | FileCheck %s
// RUN: %clangxx_flexfat -O3 %s -o %t && %run %t

#include "../flexfat_test.h"

int main() {
  char *p = allocate(15);
  int unused = p[15];
}
// CHECK: FLEXFAT ERROR: out-of-bounds error detected!
