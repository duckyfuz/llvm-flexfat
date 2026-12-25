// Stale interior pointers, and pointers into slots that were never handed out,
// are reported as temporal errors.
// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t free 2>&1 | FileCheck %s --check-prefix=FREE --implicit-check-not='interior free' && \
// DEFINE:   not %run %t realloc 2>&1 | FileCheck %s --check-prefix=REALLOC --implicit-check-not='interior free' && \
// DEFINE:   not %run %t before-first-slot 2>&1 | FileCheck %s --check-prefix=UNUSED && \
// DEFINE:   not %run %t realloc-before-first-slot 2>&1 | FileCheck %s --check-prefix=UNUSED && \
// DEFINE:   not %run %t after-last-slot 2>&1 | FileCheck %s --check-prefix=UNUSED
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

#include "../flexfat_test.h"

int main(int argc, char **argv) {
  uintptr_t first = address(allocate(5000));
  if (!strcmp(argv[1], "before-first-slot"))
    free((void *)opaque(first - 8));
  if (!strcmp(argv[1], "realloc-before-first-slot"))
    opaque(realloc((void *)opaque(first - 8), 24));
  if (!strcmp(argv[1], "after-last-slot"))
    free((void *)opaque(first + 1000008));
  char *p = allocate(23);
  free(p);
  if (!strcmp(argv[1], "realloc"))
    opaque(realloc(opaque(p + 8), 24));
  free(opaque(p + 8));
}
// FREE: FLEXFAT ERROR: temporal violation
// FREE: operation = free
// FREE: reason = generation mismatch
// REALLOC: FLEXFAT ERROR: temporal violation
// REALLOC: operation = realloc
// REALLOC: reason = generation mismatch
// UNUSED: FLEXFAT ERROR: temporal violation
// UNUSED: reason = invalid slot geometry
