// A temporal report has the source line of the first access with a wrong tag,
// and the frames of the functions it was inlined into, with or without range
// checks.
//
// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat -g %{flags} %s -o %t && \
// DEFINE:   env FLEXFAT_OPTIONS=symbolize=1 not %run %t up 2>&1 | FileCheck %s --check-prefix=UP && \
// DEFINE:   env FLEXFAT_OPTIONS=symbolize=1 not %run %t down 2>&1 | FileCheck %s --check-prefix=DOWN && \
// DEFINE:   env FLEXFAT_OPTIONS=symbolize=1 not %run %t inlined 2>&1 | FileCheck %s --check-prefix=INLINED && \
// DEFINE:   env FLEXFAT_OPTIONS=symbolize=1 not %run %t block 2>&1 | FileCheck %s --check-prefix=BLOCK && \
// DEFINE:   env FLEXFAT_OPTIONS=symbolize=1 not %run %t freed-in-loop 2>&1 | FileCheck %s --check-prefix=FREED-IN-LOOP && \
// DEFINE:   env FLEXFAT_OPTIONS=symbolize=1 not %run %t freed-in-block 2>&1 | FileCheck %s --check-prefix=FREED-IN-BLOCK
// REDEFINE: %{flags} = -O1
// RUN: %{check}
// REDEFINE: %{flags} = -O1 -fno-sanitize-flexfat-loop-range-checks
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}
// REDEFINE: %{flags} = -O2 -fno-sanitize-flexfat-loop-range-checks
// RUN: %{check}

#include "../flexfat_test.h"

#define FUNCTION __attribute__((noinline)) static

// UP: temporal violation
// UP: operation = read
FUNCTION void up(char *p, long n) {
  for (long i = 0; i < n; i++) {
    // UP: in up(char*, long) {{.*}}range_check_lines.cpp:[[@LINE+1]]
    p[i + 4] ^= 3;
    p[i] = 1;
  }
}

// DOWN: temporal violation
// DOWN: operation = write
FUNCTION int down(char *p, long n) {
  int sum = 0;
  for (long i = n; i > 0; i--) {
    // DOWN: in down(char*, long) {{.*}}range_check_lines.cpp:[[@LINE+1]]
    p[i + 8] = i;
    sum = sum * 3 + p[i];
  }
  return sum;
}

// INLINED: temporal violation
// INLINED: operation = write
__attribute__((always_inline)) static inline void set(char *p, long value) {
  // INLINED: in set(char*, long) {{.*}}range_check_lines.cpp:[[@LINE+1]]
  *p = value;
}
FUNCTION void inlined(char *p, long n) {
  for (long i = 0; i < n; i++)
    // INLINED-NEXT: in inlined(char*, long) {{.*}}range_check_lines.cpp:[[@LINE+1]]
    set(p + i, i);
}

// BLOCK: temporal violation
// BLOCK: operation = write
FUNCTION int block(char *p, long i) {
  // BLOCK: in block(char*, long) {{.*}}range_check_lines.cpp:[[@LINE+1]]
  p[i + 8] = 1;
  return p[i] +
         3 * p[i + 16];
}

static char *victim;
FUNCTION void release(long i) {
  if (i == 3)
    free(victim);
}

// FREED-IN-LOOP: temporal violation
// FREED-IN-LOOP: operation = read
FUNCTION int freed_in_loop(char *p, long n) {
  int sum = 0;
  for (long i = 0; i < n; i++) {
    p[i + 8] = 1;
    release(i);
    // FREED-IN-LOOP: in freed_in_loop(char*, long) {{.*}}range_check_lines.cpp:[[@LINE+1]]
    sum = sum * 3 + p[i];
  }
  return sum;
}

// FREED-IN-BLOCK: temporal violation
// FREED-IN-BLOCK: operation = read
FUNCTION int freed_in_block(char *p, long i) {
  p[i + 8] = 1;
  release(i);
  // FREED-IN-BLOCK: in freed_in_block(char*, long) {{.*}}range_check_lines.cpp:[[@LINE+1]]
  return p[i];
}

int main(int argc, char **argv) {
  const char *name = argv[1];
  char *p = victim = allocate(100);
  if (!strcmp(name, "freed-in-loop"))
    return freed_in_loop(p, opaque(50));
  if (!strcmp(name, "freed-in-block"))
    return freed_in_block(p, opaque(3));
  free(p);
  if (!strcmp(name, "up"))
    up(p, opaque(50));
  if (!strcmp(name, "down"))
    return down(p, opaque(50));
  if (!strcmp(name, "inlined"))
    inlined(p, opaque(50));
  if (!strcmp(name, "block"))
    return block(p, opaque(3));
}
