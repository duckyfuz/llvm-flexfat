// Bounds errors of a loop or a group are found before its first access in
// temporal modes too, even if a call in it could free the object.
//
// RUN: %clangxx_flexfat -O1 %s -o %t.O1
// RUN: %run %t.O1 | FileCheck %s --check-prefix=EARLY
// RUN: %clangxx_flexfat -O3 %s -o %t.O3
// RUN: %run %t.O3 | FileCheck %s --check-prefix=EARLY
// RUN: %clangxx_flexfat -O1 -fno-sanitize-flexfat-loop-range-checks %s -o %t.off
// RUN: %run %t.off | FileCheck %s --check-prefix=LATE

#include "../flexfat_test.h"

#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define FUNCTION __attribute__((noinline)) static void

// Shared with the parent process. A volatile store might not return, which would
// keep the checks in place.
static long *steps;
static char *other;
static long release_at = -1;

FUNCTION release(long i) {
  if (i == release_at)
    free(other);
}

FUNCTION loop(char *p, long n) {
  for (long i = 0; i < n; i++) {
    p[i] = i;
    *steps = i + 1;
  }
}
FUNCTION loop_with_call(char *p, long n) {
  for (long i = 0; i < n; i++) {
    p[i] = i;
    *steps = i + 1;
    release(i);
  }
}
FUNCTION group(char *p, long i) {
  p[0] = 1;
  *steps = 1;
  p[4096] = 2;
}
FUNCTION group_with_call(char *p, long i) {
  p[0] = 1;
  *steps = 1;
  release(i);
  p[4096] = 2;
}

int main() {
  steps = (long *)mmap(nullptr, sizeof(long), PROT_READ | PROT_WRITE,
                       MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  assert(steps != MAP_FAILED);
  struct {
    const char *name;
    void (*run)(char *, long);
  } tests[] = {{"loop", loop},
               {"loop_with_call", loop_with_call},
               {"group", group},
               {"group_with_call", group_with_call}};
  for (auto &test : tests) {
    fflush(stdout);
    *steps = 0;
    pid_t child = fork();
    if (!child) {
      close(2);
      char *p = allocate(100);
      other = allocate(100);
      test.run(p, opaque(4096));
      _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    printf("%s: %s %s\n", test.name, status ? "error" : "ok",
           *steps ? "late" : "early");
  }
}

// EARLY: loop: error early
// EARLY: loop_with_call: error early
// EARLY: group: error early
// EARLY: group_with_call: error early
// LATE: loop: error late
// LATE: loop_with_call: error late
// LATE: group: error late
// LATE: group_with_call: error late
