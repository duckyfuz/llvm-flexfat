// The reports of two range checks are not merged, which would lose their lines.
//
// RUN: %clangxx_flexfat -O1 -g %s -o %t.O1
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O1 first 2>&1 | FileCheck %s --check-prefixes=CHECK,FIRST
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O1 second 2>&1 | FileCheck %s --check-prefixes=CHECK,SECOND
// RUN: %clangxx_flexfat -O2 -g %s -o %t.O2
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O2 first 2>&1 | FileCheck %s --check-prefixes=CHECK,FIRST
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O2 second 2>&1 | FileCheck %s --check-prefixes=CHECK,SECOND

#include "../flexfat_test.h"

// CHECK: temporal violation
__attribute__((noinline)) static long loops(long *p, long n, bool first) {
  long sum = 0;
  if (first) {
    for (long i = 0; i < n; i++)
      // FIRST: in loops(long*, long, bool) {{.*}}range_report_merging.cpp:[[@LINE+1]]
      sum += p[i];
  } else {
    for (long i = 0; i < n; i++)
      // SECOND: in loops(long*, long, bool) {{.*}}range_report_merging.cpp:[[@LINE+1]]
      sum = sum * 3 ^ p[i];
  }
  return sum;
}

int main(int argc, char **argv) {
  long *p = (long *)allocate(100);
  free(p);
  return loops(p, opaque(10), !strcmp(argv[1], "first"));
}
