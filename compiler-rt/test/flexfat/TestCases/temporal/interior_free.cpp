// A stale interior pointer is reported as a temporal error.
// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t free 2>&1 | FileCheck %s --check-prefix=FREE --implicit-check-not='interior free' && \
// DEFINE:   not %run %t realloc 2>&1 | FileCheck %s --check-prefix=REALLOC --implicit-check-not='interior free'
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

#include "../flexfat_test.h"

int main(int argc, char **argv) {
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
