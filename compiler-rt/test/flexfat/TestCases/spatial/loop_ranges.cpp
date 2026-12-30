// Range checks before a loop must report an error exactly when one of the
// per-access checks they replace would have.
//
// RUN: %clangxx_flexfat -O1 -fno-sanitize-flexfat-loop-range-checks %s -o %t.O1.off
// RUN: %clangxx_flexfat -O1 %s -o %t.O1.on
// RUN: %clangxx_flexfat -O3 -fno-vectorize -fno-sanitize-flexfat-loop-range-checks %s -o %t.O3.off
// RUN: %clangxx_flexfat -O3 -fno-vectorize %s -o %t.O3.on
// RUN: %clangxx_flexfat -O3 -fno-sanitize-flexfat-loop-range-checks %s -o %t.vec.off
// RUN: %clangxx_flexfat -O3 %s -o %t.vec.on
// RUN: %clangxx_flexfat -O3 -fsanitize-flexfat-check-whole-access -fno-sanitize-flexfat-loop-range-checks %s -o %t.whole.off
// RUN: %clangxx_flexfat -O3 -fsanitize-flexfat-check-whole-access %s -o %t.whole.on
// RUN: %run %t.O1.off > %t.O1.expected
// RUN: %run %t.O1.on > %t.O1.actual
// RUN: diff %t.O1.expected %t.O1.actual
// RUN: %run %t.O3.off > %t.O3.expected
// RUN: %run %t.O3.on > %t.O3.actual
// RUN: diff %t.O3.expected %t.O3.actual
// RUN: %run %t.vec.off > %t.vec.expected
// RUN: %run %t.vec.on > %t.vec.actual
// RUN: diff %t.vec.expected %t.vec.actual
// RUN: %run %t.whole.off > %t.whole.expected
// RUN: %run %t.whole.on > %t.whole.actual
// RUN: diff %t.whole.expected %t.whole.actual
// RUN: FileCheck %s < %t.O1.actual

#include "../flexfat_test.h"

#include <sys/wait.h>
#include <unistd.h>

// The offset is separate because passing an out-of-bounds pointer is itself an
// error, which would hide the loop checks.
#define LOOP __attribute__((noinline)) static void

LOOP up(char *base, long offset, long n) {
  char *p = base + offset;
  for (int i = 0; i < (int)n; i++)
    p[i] += 1;
}
LOOP down(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = n - 1; i >= 0; i--)
    p[i] += 1;
}
LOOP ints(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 0; i < n / 4; i++)
    ((int *)p)[i] += 1;
}
LOOP strided(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 0; i < n; i += 3)
    p[i] ^= 1;
}
LOOP stencil(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 1; i < n - 1; i++)
    p[i] = p[i - 1] + p[i] + p[i + 1];
}
LOOP pointer_walk(char *base, long offset, long n) {
  char *p = base + offset;
  for (char *q = p, *end = p + n; q < end; ++q)
    *q += 1;
}
LOOP conditional(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 0; i < n; i++)
    if (i % 5 == 2)
      p[i] += 1;
}
LOOP early_exit(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 0; i < n; i++) {
    if (p[i] == 7)
      break;
    p[i] += 1;
  }
}
LOOP nested(char *base, long offset, long n) {
  char *p = base + offset;
  for (long row = 0; row < n / 8; row++)
    for (long i = 0; i < 8; i++)
      p[row * 8 + i] += 1;
}

struct {
  const char *name;
  void (*run)(char *, long, long);
} loops[] = {
    {"up", up},
    {"down", down},
    {"ints", ints},
    {"strided", strided},
    {"stencil", stencil},
    {"pointer_walk", pointer_walk},
    {"conditional", conditional},
    {"early_exit", early_exit},
    {"nested", nested},
};

int main() {
  const long offsets[] = {-1, 0, 5, 16};
  const long counts[] = {-1, 0, 1, 7, 15, 16, 26, 31, 32, 47, 58, 63, 64, 90};
  for (auto &loop : loops) {
    int errors = 0;
    for (long offset : offsets)
      for (long n : counts) {
        fflush(stdout);
        pid_t child = fork();
        if (!child) {
          // Reports are compared by exit status only.
          close(2);
          // Occupies a 64-byte POW2 slot. The neighbours absorb any overflow
          // that the default start-address checks miss.
          char *p[3];
          for (char *&q : p)
            q = (char *)calloc(1, 63);
          if (p[1])
            loop.run(p[1], offset, n);
          _exit(0);
        }
        int status = 0;
        waitpid(child, &status, 0);
        bool error = status != 0;
        errors += error;
        printf("%s offset=%ld n=%ld %s\n", loop.name, offset, n,
               error ? "error" : "ok");
      }
    printf("%s total %s\n", loop.name, errors ? "some errors" : "no errors");
  }
}

// CHECK: up offset=-1 n=-1 ok
// CHECK: up offset=-1 n=1 error
// CHECK: up offset=0 n=0 ok
// CHECK: up offset=0 n=63 ok
// CHECK: up offset=0 n=64 error
// CHECK: down offset=0 n=63 ok
// CHECK: down offset=0 n=64 error
// CHECK: early_exit offset=0 n=63 ok
// CHECK: nested total some errors
