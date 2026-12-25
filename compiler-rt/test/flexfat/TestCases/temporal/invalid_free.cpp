// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t double-free 2>&1 | FileCheck %s --check-prefix=FREE && \
// DEFINE:   not %run %t double-delete 2>&1 | FileCheck %s --check-prefix=FREE && \
// DEFINE:   not %run %t stale-free 2>&1 | FileCheck %s --check-prefix=FREE && \
// DEFINE:   not %run %t realloc 2>&1 | FileCheck %s --check-prefix=REALLOC && \
// DEFINE:   not %run %t stale-realloc 2>&1 | FileCheck %s --check-prefix=REALLOC && \
// DEFINE:   not %run %t realloc-zero 2>&1 | FileCheck %s --check-prefix=REALLOC
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

#include "../flexfat_test.h"

int main(int argc, char **argv) {
  const char *bug = argv[1];
  if (!strcmp(bug, "double-delete")) {
    int *object = opaque(new int);
    delete object;
    delete opaque(object);
  }
  char *p = allocate(23);
  free(p);
  if (!strncmp(bug, "stale", 5))
    assert(untag(allocate(23)) == untag(p));
  if (!strcmp(bug, "double-free") || !strcmp(bug, "stale-free"))
    free(opaque(p));
  if (!strcmp(bug, "realloc") || !strcmp(bug, "stale-realloc"))
    opaque(realloc(opaque(p), 24));
  if (!strcmp(bug, "realloc-zero"))
    opaque(realloc(opaque(p), 0));
}
// FREE: FLEXFAT ERROR: temporal violation
// FREE: operation = free
// FREE: reason = generation mismatch
// REALLOC: FLEXFAT ERROR: temporal violation
// REALLOC: operation = realloc
// REALLOC: reason = generation mismatch
