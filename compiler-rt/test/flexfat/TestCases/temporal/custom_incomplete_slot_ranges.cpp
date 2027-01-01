// REQUIRES: custom-sizes
// Every access to a slot that crosses the end of its region is an error, whatever
// the tag. This includes accesses that are checked together.
//
// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t up start 0 2>&1 | FileCheck %s --check-prefixes=INVALID,READ && \
// DEFINE:   not %run %t up start 1 2>&1 | FileCheck %s --check-prefixes=INVALID,READ && \
// DEFINE:   not %run %t up end 0 2>&1 | FileCheck %s --check-prefixes=INVALID,READ && \
// DEFINE:   not %run %t up end 1 2>&1 | FileCheck %s --check-prefixes=INVALID,READ && \
// DEFINE:   not %run %t call start 0 2>&1 | FileCheck %s --check-prefixes=INVALID,READ && \
// DEFINE:   not %run %t call end 0 2>&1 | FileCheck %s --check-prefixes=INVALID,READ && \
// DEFINE:   not %run %t block start 0 2>&1 | FileCheck %s --check-prefixes=INVALID,WRITE && \
// DEFINE:   not %run %t block start 1 2>&1 | FileCheck %s --check-prefixes=INVALID,WRITE && \
// DEFINE:   not %run %t block end 0 2>&1 | FileCheck %s --check-prefixes=INVALID,WRITE && \
// DEFINE:   not %run %t block end 1 2>&1 | FileCheck %s --check-prefixes=INVALID,WRITE && \
// DEFINE:   %run %t none start 0
// REDEFINE: %{flags} = -O1
// RUN: %{check}
// REDEFINE: %{flags} = -O1 -fno-sanitize-flexfat-loop-range-checks
// RUN: %{check}
// REDEFINE: %{flags} = -O3
// RUN: %{check}
// REDEFINE: %{flags} = -O3 -fsanitize-flexfat-check-whole-access
// RUN: %{check}

#include "../flexfat_test.h"

static constexpr uintptr_t kRegionSize = 1ULL << 38;

// Returns an address with three more bytes of the same slot after it.
static uintptr_t incompleteSlot(bool atEnd) {
  for (size_t size = 33;; size += 16) {
    char *p = allocate(size);
    uintptr_t start = untag(p) / kRegionSize * kRegionSize;
    uintptr_t end = start + kRegionSize;
    // The last byte of a slot is reserved.
    if (atEnd && end % slotSize(p) > 4)
      return end - 4;
    if (!atEnd && start % slotSize(p) && slotSize(p) - start % slotSize(p) > 4)
      return start;
  }
}

#define FUNCTION __attribute__((noinline)) static int

FUNCTION up(char *p, long n) {
  int sum = 0;
  for (long i = 0; i < n; i++)
    sum = sum * 3 + p[i];
  return sum;
}
FUNCTION release(void *p, long i) {
  if (i == 100)
    free(p);
  return i;
}
FUNCTION call(char *p, long n) {
  int sum = 0;
  for (long i = 0; i < n; i++)
    sum = sum * 3 + p[i] + release(nullptr, i);
  return sum;
}
FUNCTION block(char *p, long) {
  p[2] = 1;
  return p[0] + 3 * p[1];
}

int main(int argc, char **argv) {
  uintptr_t raw = incompleteSlot(!strcmp(argv[2], "end"));
  char *forged = opaque((char *)(raw | (uintptr_t)atoi(argv[3]) << 56));
  if (!strcmp(argv[1], "up"))
    opaque(up(forged, opaque(3)));
  if (!strcmp(argv[1], "call"))
    opaque(call(forged, opaque(3)));
  if (!strcmp(argv[1], "block"))
    opaque(block(forged, 0));
  if (!strcmp(argv[1], "none"))
    opaque(up(forged, opaque(0)));
}
// INVALID: temporal violation
// READ: operation = read
// WRITE: operation = write
// INVALID: metadata = unavailable (invalid slot geometry)
