// REQUIRES: custom-sizes
// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   %run %t in-bounds && \
// DEFINE:   not %run %t read 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t write 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t escape 2>&1 | FileCheck %s --check-prefix=READ
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O1
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}
// REDEFINE: %{flags} = -O3
// RUN: %{check}

#include "../flexfat_test.h"

int main(int argc, char **argv) {
  const char *access = argv[1];
  char *p = allocate(47);
  assert(slotSize(p) == 48);
  assert(__flexfat_get_base(address(p) + 47) == address(p));
  size_t end = opaque(47);
  if (!strcmp(access, "in-bounds")) {
    ((volatile char *)p)[end - 1] = 1;
    opaque(p + end);
  }
  if (!strcmp(access, "read"))
    return ((volatile char *)p)[end];
  if (!strcmp(access, "write"))
    ((volatile char *)p)[end] = 1;
  if (!strcmp(access, "escape"))
    opaque(p + end + 24);
}
// READ: FLEXFAT ERROR: out-of-bounds error detected!
// READ: operation = read
// WRITE: FLEXFAT ERROR: out-of-bounds error detected!
// WRITE: operation = write
