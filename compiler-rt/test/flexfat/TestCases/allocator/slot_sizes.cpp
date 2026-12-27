// UNSUPPORTED: right-align
// RUN: %clangxx_flexfat -fno-builtin -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fno-builtin -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

static void checkFits(size_t request, size_t alignment) {
  void *p;
  assert(!posix_memalign(&p, alignment, request));
  assert(untag(p) % alignment == 0);
  assert(usableSize(p) >= request);
  memset(p, 1, request);
  free(p);
}

int main() {
  size_t slot = 1;
  for (unsigned sizeClass = 0; sizeClass < 12; ++sizeClass) {
    char *p = allocate(slot);
    slot = slotSize(p);
    free(p);

    p = allocate(slot - 1);
    assert(slotSize(p) == slot);
    free(p);
    p = allocate(slot);
    assert(slotSize(p) > slot);
    free(p);

    for (size_t request : {slot - 1, slot, slot + 1})
      for (size_t alignment : {16, 64, 4096})
        checkFits(request, alignment);
  }

  char *p = allocate(0);
  assert(usableSize(p) >= 1);
  free(p);
  assert(!malloc(opaque(SIZE_MAX)));
}
