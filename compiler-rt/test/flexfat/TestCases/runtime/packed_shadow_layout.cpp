// REQUIRES: tbi-packed-shadow
// RUN: %clangxx -O2 -fno-builtin %flexfat_config_flags -c %s -o %t.o
// RUN: %clangxx_flexfat %t.o -o %t && %run %t

#include "flexfat/flexfat_config.h"
#include "flexfat/flexfat_interface.h"
#include <assert.h>
#include <stdlib.h>

using namespace __flexfat;

static volatile u8 *const kForeignGeneration = (u8 *)0x200000000000;
static constexpr uptr kPackedBytes = 1 << 29;

int main() {
  __flexfat_init();
  volatile u8 *classStart = kForeignGeneration - kPackedBytes;
  for (uptr sizeClass = 0; sizeClass < kNumSizeClasses; ++sizeClass) {
    uptr size = SizeClassToSize(sizeClass);
    void *p = malloc(size - 1);
    uptr raw = Untag((uptr)p);
    assert(GetRegionIndex(raw) == sizeClass);
    uptr slot = (raw - GetRegionStart(sizeClass)) / size;
    volatile u8 *generation = classStart + slot;
    assert(*generation == 0);
    free(p);
    assert(*generation == 1);
    assert(generation[1] == 0);
    classStart += kRegionSize / size;
  }
  assert(*kForeignGeneration == 0);
}
