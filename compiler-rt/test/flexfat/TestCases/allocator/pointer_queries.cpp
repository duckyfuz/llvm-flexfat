// DEFINE: %{flags} = %if right-align %{-DRIGHT_ALIGN%}
// RUN: %clangxx_flexfat %{flags} -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat %{flags} -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

int main() {
  char *p = allocate(100);
  size_t size = slotSize(p);
  assert(size > 100);
#ifndef RIGHT_ALIGN
  assert(slotBase(p) == untag(p));
#endif
  // The queries keep the tag of the pointer.
  uintptr_t base = address(p) - (untag(p) - slotBase(p));
  for (size_t offset : {(size_t)0, (size_t)50, size - 1}) {
    uintptr_t interior = base + offset;
    assert(__flexfat_get_base(interior) == base);
    assert(__flexfat_get_size(interior) == size);
    assert(__flexfat_get_offset(interior) == offset);
    assert(__flexfat_get_usable_size(interior) == size - 1 - offset);
  }

  int stack;
  for (uintptr_t foreign :
       {address(&stack), (uintptr_t)0, (uintptr_t)1 << 48}) {
    assert(__flexfat_get_base(foreign) == 0);
    assert(__flexfat_get_size(foreign) == SIZE_MAX);
  }
}
