// UNSUPPORTED: right-align
// RUN: %clangxx_flexfat -fno-builtin -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fno-builtin -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

int main() {
  char *p = allocate(23);
  memset(p, 7, 23);
  assert(realloc(p, 24) == p);

  char *grown = (char *)realloc(p, 1000);
  assert(untag(grown) != untag(p) && grown[0] == 7 && grown[22] == 7);

  char *shrunk = (char *)realloc(grown, 8);
  assert(untag(shrunk) != untag(grown) && shrunk[0] == 7 && shrunk[7] == 7);

  assert(!realloc(shrunk, SIZE_MAX));
  assert(shrunk[7] == 7);

  char *separate = (char *)realloc(shrunk, 0);
  assert(untag(separate) != untag(shrunk) && shrunk[7] == 7);
  free(separate);
  free(shrunk);
}
