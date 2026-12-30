// A report from a range check has the source line of an access in the loop, and
// the frames of the functions it was inlined into.
//
// RUN: %clangxx_flexfat -O1 -g %s -o %t.O1
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O1 direct 2>&1 | FileCheck %s --check-prefix=DIRECT
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O1 after 2>&1 | FileCheck %s --check-prefix=AFTER
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O1 inlined 2>&1 | FileCheck %s --check-prefix=INLINED
// RUN: %clangxx_flexfat -O2 -g %s -o %t.O2
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O2 direct 2>&1 | FileCheck %s --check-prefix=DIRECT
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O2 after 2>&1 | FileCheck %s --check-prefix=AFTER
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O2 inlined 2>&1 | FileCheck %s --check-prefix=INLINED

#include "../flexfat_test.h"

__attribute__((noinline)) static void direct(char *p, long n) {
  for (long i = 0;
       i < n;
       i++)
    // DIRECT: in direct(char*, long) {{.*}}loop_range_lines.cpp:[[@LINE+1]]
    p[i] += 1;
}

static int first;

__attribute__((noinline)) static void after(char *p, int *q, long n) {
  first = q[0];
  for (long i = 0; i < n; i++)
    // AFTER: in after(char*, int*, long) {{.*}}loop_range_lines.cpp:[[@LINE+1]]
    p[i] += 1;
}

__attribute__((always_inline)) static inline void fill(char *p, long n) {
  for (long i = 0; i < n; i++)
    // INLINED: in fill(char*, long) {{.*}}loop_range_lines.cpp:[[@LINE+1]]
    p[i] += 1;
}
__attribute__((noinline)) static void inlined(char *p, long n) {
  first = 1;
  // INLINED-NEXT: in inlined(char*, long) {{.*}}loop_range_lines.cpp:[[@LINE+1]]
  fill(p, n);
}

int main(int argc, char **argv) {
  char *p = allocate(63);
  long n = opaque(100);
  if (!strcmp(argv[1], "direct"))
    direct(p, n);
  if (!strcmp(argv[1], "after"))
    after(p, (int *)allocate(8), n);
  if (!strcmp(argv[1], "inlined"))
    inlined(p, n);
}
