// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 -fno-builtin %s -o %t && %run %t

#include "../flexfat_test.h"

int main() {
  void *(*volatile copy)(void *, const void *, size_t) = memcpy;
  void *(*volatile move)(void *, const void *, size_t) = memmove;
  void *(*volatile set)(void *, int, size_t) = memset;
  char *freed = allocate(23);
  free(freed);
  size_t zero = opaque(0);
  for (char *p : {(char *)nullptr, freed}) {
    memcpy(p, p, zero);
    memmove(p, p, zero);
    memset(p, 0, zero);
    assert(copy(p, p, 0) == p);
    assert(move(p, p, 0) == p);
    assert(set(p, 0, 0) == p);
  }
  char *empty = strndup(freed, zero);
  assert(empty && !*empty);
  free(empty);

  volatile char *invalid = opaque((volatile char *)16);
  for (size_t i = 0; i < zero; ++i)
    invalid[i] = 0;
}
