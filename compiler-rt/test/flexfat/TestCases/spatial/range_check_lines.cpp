// A report from a check for several accesses has the operation and the source
// line of the access that it blames, and the frames of the functions that this
// access was inlined into. Reports of two checks are not merged, which would
// lose their lines.
//
// A bounds report blames the lowest access or the one that ends last. A tag
// report blames the first one that is made.
//
// DEFINE: %{flags} =
// DEFINE: %{run} = env FLEXFAT_OPTIONS=symbolize=1 not %run %t
// DEFINE: %{check} = %clangxx_flexfat -g %{flags} %s -o %t && \
// DEFINE:   %{run} block live -4 2>&1 | FileCheck %s --check-prefixes=BOUNDS,BLOCK-READ && \
// DEFINE:   %{run} block live 56 2>&1 | FileCheck %s --check-prefixes=BOUNDS,BLOCK-WRITE && \
// DEFINE:   %{run} up live -4 2>&1 | FileCheck %s --check-prefixes=BOUNDS,UP-READ && \
// DEFINE:   %{run} up live 52 2>&1 | FileCheck %s --check-prefixes=BOUNDS,UP-WRITE && \
// DEFINE:   %{run} down live 52 2>&1 | FileCheck %s --check-prefixes=BOUNDS,DOWN-WRITE
// DEFINE: %{check-tags} = \
// DEFINE:   %{run} block freed 0 2>&1 | FileCheck %s --check-prefixes=TAG,BLOCK-WRITE && \
// DEFINE:   %{run} up freed 0 2>&1 | FileCheck %s --check-prefixes=TAG,UP-READ && \
// DEFINE:   %{run} down freed 0 2>&1 | FileCheck %s --check-prefixes=TAG,DOWN-WRITE && \
// DEFINE:   %{run} call live 0 2>&1 | FileCheck %s --check-prefixes=TAG,CALL
// REDEFINE: %{flags} = -O1
// RUN: %{check}
// RUN: %if tbi %{ %{check-tags} %}
// REDEFINE: %{flags} = -O2
// RUN: %{check}
// RUN: %if tbi %{ %{check-tags} %}

#include "../flexfat_test.h"

// BOUNDS: out-of-bounds
// TAG: temporal violation
// BLOCK-READ: operation = read
// BLOCK-WRITE: operation = write
// UP-READ: operation = read
// UP-WRITE: operation = write
// DOWN-WRITE: operation = write
// CALL: operation = read

#define FUNCTION __attribute__((noinline)) static int

__attribute__((always_inline)) static inline int get(char *p) {
  // BLOCK-READ: in get(char*) {{.*}}range_check_lines.cpp:[[@LINE+2]]
  // UP-READ: in get(char*) {{.*}}range_check_lines.cpp:[[@LINE+1]]
  return *p;
}
__attribute__((always_inline)) static inline void set(char *p, int value) {
  // BLOCK-WRITE: in set(char*, int) {{.*}}range_check_lines.cpp:[[@LINE+2]]
  // UP-WRITE: in set(char*, int) {{.*}}range_check_lines.cpp:[[@LINE+1]]
  *p = value;
}

FUNCTION block(char *p, long i) {
  // BLOCK-WRITE-NEXT: in block(char*, long) {{.*}}range_check_lines.cpp:[[@LINE+1]]
  set(p + i + 8, 1);
  // BLOCK-READ-NEXT: in block(char*, long) {{.*}}range_check_lines.cpp:[[@LINE+1]]
  return get(p + i);
}

// The loops are in one function, so their reports could be merged.
FUNCTION loops(char *p, long offset, long n, bool up) {
  int sum = 0;
  if (up)
    for (long i = offset; i < offset + n; i++) {
      // UP-READ-NEXT: in loops(char*, long, long, bool) {{.*}}range_check_lines.cpp:[[@LINE+1]]
      sum = sum * 3 + get(p + i);
      // UP-WRITE-NEXT: in loops(char*, long, long, bool) {{.*}}range_check_lines.cpp:[[@LINE+1]]
      set(p + i + 8, sum);
    }
  else
    for (long i = offset + n - 1; i >= offset; i--) {
      // DOWN-WRITE: in loops(char*, long, long, bool) {{.*}}range_check_lines.cpp:[[@LINE+1]]
      p[i + 8] = i;
      sum = sum * 3 + p[i];
    }
  return sum;
}

FUNCTION release(char *p, long i) {
  if (i == 3)
    free(p);
  return 0;
}
// Each access keeps its own tag check.
FUNCTION call(char *p, long n) {
  int sum = 0;
  for (long i = 0; i < n; i++) {
    p[i + 8] = 1;
    release(p, i);
    // CALL: in call(char*, long) {{.*}}range_check_lines.cpp:[[@LINE+1]]
    sum = sum * 3 + p[i];
  }
  return sum;
}

int main(int argc, char **argv) {
  char *p = allocate(63);
  long offset = opaque(atol(argv[3]));
  if (!strcmp(argv[2], "freed"))
    free(p);
  if (!strcmp(argv[1], "block"))
    return block(p, offset);
  if (!strcmp(argv[1], "call"))
    return call(p, opaque(8));
  return loops(p, offset, opaque(8), !strcmp(argv[1], "up"));
}
