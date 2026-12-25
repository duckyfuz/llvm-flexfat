// REQUIRES: tbi
// DEFINE: %{flags} =
// DEFINE: %{size} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t visible-read %{size} 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t opaque-read %{size} 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t last-byte-read %{size} 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t write %{size} 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t reused-slot %{size} 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t shrunk %{size} 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t double-free %{size} 2>&1 | FileCheck %s --check-prefix=FREE && \
// DEFINE:   not %run %t empty-double-free %{size} 2>&1 | FileCheck %s --check-prefix=FREE && \
// DEFINE:   not %run %t realloc %{size} 2>&1 | FileCheck %s --check-prefix=REALLOC && \
// DEFINE:   not %run %t memset %{size} 2>&1 | FileCheck %s --check-prefix=WRITE
// REDEFINE: %{flags} = -O0
// REDEFINE: %{size} = 17
// RUN: %{check}
// REDEFINE: %{size} = 100000
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// REDEFINE: %{size} = 17
// RUN: %{check}
// REDEFINE: %{size} = 100000
// RUN: %{check}

#include "../flexfat_test.h"

int main(int argc, char **argv) {
  const char *bug = argv[1];
  size_t size = atoi(argv[2]);
  if (!strcmp(bug, "empty-double-free")) {
    char *empty = allocate(0);
    free(empty);
    free(opaque(empty));
  }
  volatile char *p = (volatile char *)malloc(size);
  volatile char *hidden = opaque(p);
  p[0] = p[size - 1] = 1;
  if (!strcmp(bug, "shrunk")) {
    // Shrinking moves the object even within its class.
    opaque(realloc((void *)hidden, size - 1));
    return p[0];
  }
  free((void *)hidden);
  if (!strcmp(bug, "visible-read"))
    return p[0];
  if (!strcmp(bug, "opaque-read"))
    return hidden[0];
  if (!strcmp(bug, "last-byte-read"))
    return p[size - 1];
  if (!strcmp(bug, "write"))
    p[0] = 1;
  if (!strcmp(bug, "reused-slot")) {
    // The new object fills the slot, so it covers the stale one.
    char *q = allocate(slotSize(p) - 1);
    assert(__flexfat_get_offset(address(q)) == 0);
    assert(untag(q) + slotSize(q) - 1 - size == untag(p));
    return p[0];
  }
  if (!strcmp(bug, "double-free"))
    free((void *)hidden);
  if (!strcmp(bug, "realloc"))
    opaque(realloc((void *)hidden, size - 1));
  if (!strcmp(bug, "memset"))
    memset((void *)hidden, 0, opaque(size));
}
// READ: FLEXFAT ERROR: temporal violation
// READ: operation = read
// READ: reason = generation mismatch
// WRITE: FLEXFAT ERROR: temporal violation
// WRITE: operation = write
// WRITE: reason = generation mismatch
// FREE: FLEXFAT ERROR: temporal violation
// FREE: operation = free
// FREE: reason = generation mismatch
// REALLOC: FLEXFAT ERROR: temporal violation
// REALLOC: operation = realloc
// REALLOC: reason = generation mismatch
