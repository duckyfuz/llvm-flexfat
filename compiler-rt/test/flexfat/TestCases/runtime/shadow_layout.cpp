// REQUIRES: tbi-shadow
// RUN: %clangxx -O2 %flexfat_config_flags -c %s -o %t.o
// RUN: %clangxx_flexfat %t.o -o %t && %run %t

#include "flexfat/flexfat_config.h"
#include "flexfat/flexfat_interface.h"
#include <assert.h>

using namespace __flexfat;

static volatile u8 *const kForeignGeneration = (u8 *)0x200000000000;

int main() {
  __flexfat_init();
  for (uptr sizeClass = 0; sizeClass < kNumSizeClasses; ++sizeClass) {
    uptr size = SizeClassToSize(sizeClass);
    void *p = __flexfat_malloc(size - 1);
    uptr raw = Untag((uptr)p);
    assert(GetRegionIndex(raw) == sizeClass);
    volatile u8 *generation = kForeignGeneration + raw / kMinSize;
    assert(*generation == 0);
    __flexfat_free(p);
    assert(*generation == 1);
    assert(generation[size / kMinSize] == 0);
  }
  assert(*kForeignGeneration == 0);
}
