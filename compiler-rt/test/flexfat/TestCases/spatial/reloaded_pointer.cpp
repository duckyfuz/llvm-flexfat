// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t read 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t write 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memcpy 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t memset 2>&1 | FileCheck %s --check-prefix=WRITE
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}
// REDEFINE: %{flags} = -O3
// RUN: %{check}

#include "../flexfat_test.h"

static char *volatile cursor;

int main(int argc, char **argv) {
  const char *access = argv[1];
  char *p = allocate(23);
  char *neighbor = allocate(23);
  assert(untag(neighbor) == untag(p) + slotSize(p));
  void *(*volatile copy)(void *, const void *, size_t) = memcpy;
  void *(*volatile set)(void *, int, size_t) = memset;
  char byte;
  for (cursor = p; untag(cursor) != untag(neighbor); cursor = cursor + 1) {
    if (!strcmp(access, "read"))
      (void)*(volatile char *)cursor;
    if (!strcmp(access, "write"))
      *(volatile char *)cursor = 1;
    if (!strcmp(access, "memcpy"))
      copy(&byte, cursor, 1);
    if (!strcmp(access, "memset"))
      set(cursor, 0, 1);
  }
}
// READ: FLEXFAT ERROR: out-of-bounds error detected!
// READ: operation = read
// WRITE: FLEXFAT ERROR: out-of-bounds error detected!
// WRITE: operation = write
