// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   %run %t in-bounds && \
// DEFINE:   not %run %t memcpy-dst 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memcpy-src 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t memcpy-constant 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memmove-dst 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memmove-src 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t memset 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memset-constant 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t strdup 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t strndup 2>&1 | FileCheck %s --check-prefix=READ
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
  char *p = allocate(17);
  char other[32] = {};
  size_t exact = opaque(17);
  size_t size = exact + 1;
  if (!strcmp(function, "in-bounds")) {
    memset(p, 'x', exact);
    memcpy(other, p, exact);
    assert(other[16] == 'x' && other[17] == 0);
    memcpy(p, other, exact);
    memmove(p + 1, p, exact - 1);
    memmove(p, p + 1, exact - 1);
    char *copy = strndup(p, exact);
    assert(strlen(copy) == 17);
    free(copy);
    p[16] = 0;
    copy = strdup(p);
    assert(strlen(copy) == 16);
    free(copy);
  }
  if (!strcmp(function, "memcpy-dst"))
    memcpy(p, other, size);
  if (!strcmp(function, "memcpy-src"))
    memcpy(other, p, size);
  if (!strcmp(function, "memcpy-constant"))
    memcpy(p, other, 18);
  if (!strcmp(function, "memmove-dst"))
    memmove(p, other, size);
  if (!strcmp(function, "memmove-src"))
    memmove(p, p + 1, exact);
  if (!strcmp(function, "memset"))
    memset(p, 0, size);
  if (!strcmp(function, "memset-constant"))
    memset(p, 0, 18);
  if (!strncmp(function, "str", 3))
    memset(p, 'x', exact);
  if (!strcmp(function, "strdup"))
    opaque(strdup(p));
  if (!strcmp(function, "strndup"))
    opaque(strndup(p, size));
  opaque(p);
  opaque(other);
}
// READ: FLEXFAT ERROR: out-of-bounds error detected!
// READ: operation = read
// WRITE: FLEXFAT ERROR: out-of-bounds error detected!
// WRITE: operation = write
