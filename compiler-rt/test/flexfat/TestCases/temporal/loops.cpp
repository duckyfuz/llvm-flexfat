// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t forward 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t backward 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t repeated 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t write 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t freed-inside 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t reused-slot 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t huge-count 2>&1 | FileCheck %s --check-prefix=READ
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O1
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}
// REDEFINE: %{flags} = -O3
// RUN: %{check}
// REDEFINE: %{flags} = -Os
// RUN: %{check}
// REDEFINE: %{flags} = -Oz
// RUN: %{check}

#include "../flexfat_test.h"

int main(int argc, char **argv) {
  const char *loop = argv[1];
  volatile char *p = allocate(100);
  size_t count = opaque(8);
  if (!strcmp(loop, "freed-inside"))
    for (size_t i = 0; i < count; ++i) {
      if (i == 1)
        free((void *)p);
      (void)p[i];
    }
  free((void *)p);
  if (!strcmp(loop, "forward"))
    for (size_t i = 0; i < count; ++i)
      (void)p[i];
  if (!strcmp(loop, "backward"))
    for (size_t i = count; i > 0; --i)
      (void)p[i];
  if (!strcmp(loop, "repeated"))
    for (size_t i = 0; i < count; ++i)
      (void)p[4];
  if (!strcmp(loop, "write"))
    for (size_t i = 0; i < count; ++i)
      p[i] = 1;
  if (!strcmp(loop, "reused-slot")) {
    assert(untag(allocate(100)) == untag(p));
    for (size_t i = 0; i < count; ++i)
      (void)p[i];
  }
  if (!strcmp(loop, "huge-count"))
    for (size_t i = 0; i < opaque(SIZE_MAX); ++i)
      (void)p[i];
}
// READ: FLEXFAT ERROR: temporal violation
// READ: operation = read
// READ: reason = generation mismatch
// WRITE: FLEXFAT ERROR: temporal violation
// WRITE: operation = write
// WRITE: reason = generation mismatch
