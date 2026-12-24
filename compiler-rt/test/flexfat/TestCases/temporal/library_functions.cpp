// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t memset 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memcpy-dst 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memcpy-src 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t memmove-dst 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t memmove-src 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t strdup 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t strndup 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t posix_memalign 2>&1 | FileCheck %s --check-prefix=WRITE
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}
// REDEFINE: %{flags} = -O2 -fno-builtin
// RUN: %{check}

#include "../flexfat_test.h"

int main(int argc, char **argv) {
  const char *function = argv[1];
  char *p = allocate(23);
  char other[8] = {};
  size_t size = opaque(8);
  free(p);
  if (!strcmp(function, "memset"))
    memset(p, 0, size);
  if (!strcmp(function, "memcpy-dst"))
    memcpy(p, other, size);
  if (!strcmp(function, "memcpy-src"))
    memcpy(other, p, size);
  if (!strcmp(function, "memmove-dst"))
    memmove(p, other, size);
  if (!strcmp(function, "memmove-src"))
    memmove(other, p, size);
  if (!strcmp(function, "strdup"))
    opaque(strdup(p));
  if (!strcmp(function, "strndup"))
    opaque(strndup(p, size));
  if (!strcmp(function, "posix_memalign"))
    return posix_memalign((void **)p, 64, 16);
  opaque(other);
}
// READ: FLEXFAT ERROR: temporal violation
// READ: operation = read
// READ: reason = generation mismatch
// WRITE: FLEXFAT ERROR: temporal violation
// WRITE: operation = write
// WRITE: reason = generation mismatch
