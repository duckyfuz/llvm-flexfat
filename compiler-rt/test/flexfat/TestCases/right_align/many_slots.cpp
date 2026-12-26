// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

// Neighbouring slots do not overlap, and freeing one leaves the others intact.

#include "../flexfat_test.h"

static constexpr size_t kCount = 64;

static void fill(char *p, size_t size, unsigned id) { memset(p, id, size); }

static void check(char *p, size_t size, unsigned id) {
  for (size_t i = 0; i < size; ++i)
    assert(p[i] == (char)id);
}

int main() {
  for (size_t size :
       {1, 8, 17, 100, 1000, 3000, 5000, 8000, 10000, 12287, 12288, 20000}) {
    char *objects[kCount];
    for (unsigned i = 0; i < kCount; ++i) {
      objects[i] = allocate(size);
      fill(objects[i], size, i);
    }
    for (unsigned i = 0; i < kCount; i += 2)
      free(objects[i]);
    for (unsigned i = 1; i < kCount; i += 2)
      check(objects[i], size, i);
    for (unsigned i = 0; i < kCount; i += 2) {
      objects[i] = allocate(size);
      fill(objects[i], size, i);
    }
    for (unsigned i = 0; i < kCount; ++i) {
      check(objects[i], size, i);
      free(objects[i]);
    }
  }
}
