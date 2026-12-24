// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t memcpy-dst 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memcpy-src 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t memcpy-constant 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memmove-dst 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memmove-src 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t memset 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memset-constant 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memset-huge 2>&1 | FileCheck %s --check-prefix=WRITE
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}
// REDEFINE: %{flags} = -O0 -fno-builtin
// RUN: %{check}
// REDEFINE: %{flags} = -O2 -fno-builtin
// RUN: %{check}

#include "../flexfat_test.h"

int main(int argc, char **argv) {
  const char *function = argv[1];
  char *p = allocate(15);
  char other[32] = {};
  size_t size = opaque(16);
  if (!strcmp(function, "memcpy-dst"))
    memcpy(p, other, size);
  if (!strcmp(function, "memcpy-src"))
    memcpy(other, p, size);
  if (!strcmp(function, "memcpy-constant"))
    memcpy(p, other, 32);
  if (!strcmp(function, "memmove-dst"))
    memmove(p, other, size);
  if (!strcmp(function, "memmove-src"))
    memmove(p, p + 4, size - 4);
  if (!strcmp(function, "memset"))
    memset(p, 0, size);
  if (!strcmp(function, "memset-constant"))
    memset(p, 0, 32);
  if (!strcmp(function, "memset-huge"))
    memset(p, 0, opaque(SIZE_MAX));
  opaque(p);
  opaque(other);
}
// READ: FLEXFAT ERROR: out-of-bounds error detected!
// READ: operation = read
// WRITE: FLEXFAT ERROR: out-of-bounds error detected!
// WRITE: operation = write
