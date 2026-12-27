// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fsanitize-flexfat-check-whole-access -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fsanitize-flexfat-check-whole-access -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

struct __attribute__((packed)) Unaligned {
  uint64_t value;
};

static char *volatile global;

__attribute__((noinline)) static void useOpaque(char *p, size_t size) {
  char *end = p + size;
  global = end;
  assert(global == end && opaque(end) == end);
  for (volatile char *q = p; q != end; ++q)
    *q = 1;
  assert(((volatile char *)p)[size - 1] == 1);
  if (size >= 8)
    assert(((volatile Unaligned *)(end - 8))->value == 0x0101010101010101);
}

// The allocation is visible to the check, unlike in useOpaque.
__attribute__((noinline)) static void useVisible(size_t size) {
  volatile char *p = (volatile char *)malloc(size);
  p[0] = 1;
  p[size - 1] = 2;
  assert(p[size - 1] == 2);
  global = (char *)p + size;
  assert(global - size == p);
  useOpaque((char *)p, size);
  free((void *)p);
}

int main() {
  for (size_t size : {1, 7, 8, 15, 16, 17, 31, 32, 33, 47, 48, 100, 4095, 4096,
                      5000, 65536, 100000})
    useVisible(size);

  volatile char *constant = (volatile char *)malloc(17);
  constant[0] = constant[16] = 1;
  opaque(constant + 17);
  free((void *)constant);
}
