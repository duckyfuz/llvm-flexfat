// A report from a check for several accesses has the operation and the source
// line of the access that it blames, and the frames of the functions that this
// access was inlined into.
//
// RUN: %clangxx_flexfat -O1 -g %s -o %t.O1
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O1 block -4 2>&1 | FileCheck %s --check-prefix=BLOCK-LOW
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O1 block 56 2>&1 | FileCheck %s --check-prefix=BLOCK-LAST
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O1 loop -4 2>&1 | FileCheck %s --check-prefix=LOOP-LOW
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O1 loop 52 2>&1 | FileCheck %s --check-prefix=LOOP-LAST
// RUN: %clangxx_flexfat -O2 -g %s -o %t.O2
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O2 block -4 2>&1 | FileCheck %s --check-prefix=BLOCK-LOW
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O2 block 56 2>&1 | FileCheck %s --check-prefix=BLOCK-LAST
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O2 loop -4 2>&1 | FileCheck %s --check-prefix=LOOP-LOW
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.O2 loop 52 2>&1 | FileCheck %s --check-prefix=LOOP-LAST
// RUN: %clangxx_flexfat -Os -g %s -o %t.Os
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.Os block -4 2>&1 | FileCheck %s --check-prefix=BLOCK-LOW
// RUN: env FLEXFAT_OPTIONS=symbolize=1 not %run %t.Os block 56 2>&1 | FileCheck %s --check-prefix=BLOCK-LAST

#include "../flexfat_test.h"

// BLOCK-LOW: operation = read
// BLOCK-LAST: operation = write
// LOOP-LOW: operation = read
// LOOP-LAST: operation = write

__attribute__((always_inline)) static inline int get(char *p) {
  // BLOCK-LOW: in get(char*) {{.*}}access_group_lines.cpp:[[@LINE+1]]
  return *p;
}
__attribute__((always_inline)) static inline void set(char *p) {
  // BLOCK-LAST: in set(char*) {{.*}}access_group_lines.cpp:[[@LINE+1]]
  *p = 1;
}
__attribute__((noinline)) static int block(char *p, long i) {
  // BLOCK-LAST-NEXT: in block(char*, long) {{.*}}access_group_lines.cpp:[[@LINE+1]]
  set(p + i + 8);
  // BLOCK-LOW-NEXT: in block(char*, long) {{.*}}access_group_lines.cpp:[[@LINE+1]]
  return get(p + i);
}

__attribute__((noinline)) static int loop(char *p, long offset, long n) {
  int sum = 0;
  for (long i = offset; i < offset + n; i++) {
    // LOOP-LOW: in loop(char*, long, long) {{.*}}access_group_lines.cpp:[[@LINE+1]]
    sum = sum * 3 + p[i];
    // LOOP-LAST: in loop(char*, long, long) {{.*}}access_group_lines.cpp:[[@LINE+1]]
    p[i + 8] = sum;
  }
  return sum;
}

int main(int argc, char **argv) {
  char *p = allocate(63);
  long i = opaque(atol(argv[2]));
  return strcmp(argv[1], "loop") ? block(p, i) : loop(p, i, opaque(8));
}
