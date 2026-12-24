// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"
#include <sys/mman.h>

static void *volatile global;

__attribute__((noinline)) static void *find(bool found, void *p) {
  void *result = MAP_FAILED;
  if (found) {
    global = p;
    result = p;
  }
  return result;
}

int main() {
  char *p = allocate(15);
  assert(opaque((void *)-1) == MAP_FAILED);
  assert(find(opaque(false), p) == MAP_FAILED);
  assert(find(opaque(true), p) == p);
  global = (void *)-1;
  assert(global == MAP_FAILED);
}
