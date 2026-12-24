// REQUIRES: tbi
// RUN: %clangxx_flexfat %s -o %t && env FLEXFAT_OPTIONS=symbolize=1 not %run %t 2>&1 | FileCheck %s

#include "../flexfat_test.h"

extern "C" void __flexfat_report_temporal_v3(uintptr_t, uintptr_t, unsigned,
                                             unsigned);

int main() {
  char *p = allocate(23);
  __flexfat_report_temporal_v3(address(p), 4, 1, 42);
}
// CHECK: FLEXFAT ERROR: temporal violation
// CHECK: operation = write
// CHECK: current generation = 42, pointer tag = 0, access size = 4
// CHECK: metadata = available, reason = generation mismatch
// CHECK: in main
