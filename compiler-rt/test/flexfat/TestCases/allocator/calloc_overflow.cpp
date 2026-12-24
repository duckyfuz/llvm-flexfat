// RUN: %clangxx_flexfat %s -o %t
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t 2>&1 | FileCheck %s
// RUN: env FLEXFAT_OPTIONS=allocator_may_return_null=1 %run %t

#include "../flexfat_test.h"
#include <errno.h>

int main() {
  assert(!calloc(opaque(4096), SIZE_MAX / 4096 + 10));
  assert(errno == ENOMEM);
}
// CHECK: SUMMARY: {{.*}}calloc-overflow{{.*}} in main
