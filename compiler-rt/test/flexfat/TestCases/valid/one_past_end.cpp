// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O3 %s -o %t && %run %t

#include "../flexfat_test.h"

static char *volatile global;

int main() {
  for (size_t size : {16, 48, 175, 4096}) {
    char *begin = allocate(size);
    char *end = begin + opaque(size);
    global = end;
    assert(global == end);
    assert(opaque(end) - begin == (ptrdiff_t)size);
    for (char *p = begin; p != end; ++p)
      *p = 1;
    free(begin);
  }
}
