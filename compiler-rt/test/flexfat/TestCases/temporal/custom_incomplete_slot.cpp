// REQUIRES: custom-sizes
// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t start 0 inline 2>&1 | FileCheck %s --check-prefix=INVALID && \
// DEFINE:   not %run %t start 0 runtime 2>&1 | FileCheck %s --check-prefix=INVALID && \
// DEFINE:   not %run %t start 1 inline 2>&1 | FileCheck %s --check-prefix=INVALID && \
// DEFINE:   not %run %t start 1 runtime 2>&1 | FileCheck %s --check-prefix=INVALID && \
// DEFINE:   not %run %t end 0 inline 2>&1 | FileCheck %s --check-prefix=INVALID && \
// DEFINE:   not %run %t end 0 runtime 2>&1 | FileCheck %s --check-prefix=INVALID && \
// DEFINE:   not %run %t end 1 inline 2>&1 | FileCheck %s --check-prefix=INVALID && \
// DEFINE:   not %run %t end 1 runtime 2>&1 | FileCheck %s --check-prefix=INVALID
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

#include "../flexfat_test.h"

static constexpr uintptr_t kRegionSize = 1ULL << 38;

static uintptr_t incompleteSlot(bool atEnd) {
  for (size_t size = 33;; size += 16) {
    char *p = allocate(size);
    uintptr_t start = untag(p) / kRegionSize * kRegionSize;
    uintptr_t end = start + kRegionSize;
    if (atEnd && end % slotSize(p))
      return end - 1;
    if (!atEnd && start % slotSize(p))
      return start;
  }
}

int main(int argc, char **argv) {
  uintptr_t raw = incompleteSlot(!strcmp(argv[1], "end"));
  uintptr_t forged = raw | (uintptr_t)atoi(argv[2]) << 56;
  if (!strcmp(argv[3], "runtime"))
    __flexfat_check_temporal(forged, 1, 0);
  return *opaque((volatile char *)forged);
}
// INVALID: metadata = unavailable (invalid slot geometry)
