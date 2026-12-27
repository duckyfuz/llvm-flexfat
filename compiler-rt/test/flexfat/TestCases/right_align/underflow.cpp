// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t read 17 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t read 100 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t write 17 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t write 100 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t escape 17 2>&1 | FileCheck %s --check-prefix=READ
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

// An underflow is reported once it leaves the slot. See also
// limits/small_underflow.cpp.

#include "../flexfat_test.h"

int main(int argc, char **argv) {
  const char *access = argv[1];
  size_t size = atoi(argv[2]);
  volatile char *p = allocate(size);
  size_t outside = opaque(slotSize(p) - size);
  if (!strcmp(access, "read"))
    return *(p - outside);
  if (!strcmp(access, "write"))
    *(p - outside) = 1;
  if (!strcmp(access, "escape"))
    opaque(p - outside);
}
// READ: FLEXFAT ERROR: out-of-bounds error detected!
// READ: operation = read
// WRITE: FLEXFAT ERROR: out-of-bounds error detected!
// WRITE: operation = write
