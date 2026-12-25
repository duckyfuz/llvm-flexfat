// REQUIRES: tbi
// DEFINE: %{storage} = %if tbi-last-byte %{-DLAST_BYTE%} %if tbi-prior-byte %{-DPRIOR_BYTE%}
// RUN: %clangxx_flexfat %{storage} -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat %{storage} -O2 %s -o %t && %run %t

// The generation of an in-slot tag mode stays at the edge of the slot, where
// the object cannot reach it.

#include "../flexfat_test.h"

__attribute__((noinline, disable_sanitizer_instrumentation)) static unsigned
readByte(uintptr_t raw) {
  return *(volatile unsigned char *)raw;
}

static void checkStoredTag(char *p, unsigned generation) {
#ifdef LAST_BYTE
  assert(readByte(slotBase(p) + slotSize(p) - 1) == generation);
#endif
#ifdef PRIOR_BYTE
  assert(readByte(slotBase(p) - 1) == generation);
#endif
}

int main() {
  for (size_t size : {0, 1, 15, 17, 100, 5000, 100000}) {
    char *p = allocate(size);
    unsigned first = tag(p);
    for (unsigned generation = first; generation < first + 4; ++generation) {
      assert(tag(p) == generation);
      assert(tag((void *)__flexfat_get_base(address(p))) == generation);
      checkStoredTag(p, generation);
      memset(p, 0xff, size);
      checkStoredTag(p, generation);
      free(p);
      checkStoredTag(p, generation + 1);
      char *q = allocate(size);
      assert(untag(q) == untag(p));
      p = q;
    }
    free(p);
  }
}
