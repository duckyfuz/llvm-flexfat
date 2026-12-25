// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat -fsanitize-flexfat-check-whole-access %{flags} %s -o %t && \
// DEFINE:   not %run %t read 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t write 2>&1 | FileCheck %s --check-prefix=WRITE
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

#include "../flexfat_test.h"

struct __attribute__((packed)) Unaligned {
  uint64_t value;
};

int main(int argc, char **argv) {
  char *p = allocate(17);
  // Only the last byte of the access is outside the object.
  volatile Unaligned *straddling = (volatile Unaligned *)(p + 10);
  if (!strcmp(argv[1], "read"))
    return straddling->value;
  straddling->value = 1;
}
// READ: FLEXFAT ERROR: out-of-bounds error detected!
// READ: operation = read
// WRITE: FLEXFAT ERROR: out-of-bounds error detected!
// WRITE: operation = write
