// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

// RUN: %clangxx_flexfat -fsanitize-flexfat-check-whole-access -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fsanitize-flexfat-check-whole-access -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

static void useEveryByte(size_t size) {
  char *p = allocate(size);
  for (size_t i = 0; i < size; ++i)
    p[i] = (char)i;
  for (size_t i = size; i > 0; --i)
    assert(p[i - 1] == (char)(i - 1));
  memmove(p + 1, p, size - 1);
  assert(p[size - 1] == (char)(size - 2));
  memset(p, 7, size);
  char *copy = allocate(size);
  memcpy(copy, p, size);
  assert(copy[0] == 7 && copy[size - 1] == 7);
  free(copy);
  free(p);
}

int main() {
  for (size_t size : {15, 16, 17, 47, 48, 175, 4096, 100000})
    useEveryByte(size);
}
