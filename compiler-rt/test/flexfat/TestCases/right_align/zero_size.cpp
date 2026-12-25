// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   %run %t valid && \
// DEFINE:   not %run %t read 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t write 2>&1 | FileCheck %s --check-prefix=WRITE
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

#include "../flexfat_test.h"

static void check(char *p) {
  assert(isManaged(p));
  assert(usableSize(p) == 0 && malloc_usable_size(p) == 0);
  // The object is empty, so its address is that of the reserved byte.
  assert(__flexfat_get_offset(address(p)) == slotSize(p) - 1);
}

int main(int argc, char **argv) {
  const char *access = argv[1];
  char *p = allocate(0);
  check(p);
  if (!strcmp(access, "read"))
    return *(volatile char *)p;
  if (!strcmp(access, "write"))
    *(volatile char *)p = 1;

  char *q = allocate(0);
  assert(q != p);
  free(p);
  free(q);
  p = opaque((char *)calloc(opaque(0), 8));
  check(p);
  free(p);
  p = opaque((char *)realloc(nullptr, opaque(0)));
  check(p);
  p = opaque((char *)realloc(p, 100));
  assert(usableSize(p) == 100);
  memset(p, 1, 100);
  free(p);
}
// READ: FLEXFAT ERROR: out-of-bounds error detected!
// READ: operation = read
// WRITE: FLEXFAT ERROR: out-of-bounds error detected!
// WRITE: operation = write
