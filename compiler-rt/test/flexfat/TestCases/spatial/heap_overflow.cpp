// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t read 15 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t read 175 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t read 100000 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t write 15 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t write 175 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t write 100000 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t far-read 15 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t underflow 15 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t loop 15 2>&1 | FileCheck %s --check-prefix=READ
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
  const char *access = argv[1];
  volatile char *p = allocate(atoi(argv[2]));
  size_t end = usableSize(p);
  if (!strcmp(access, "read"))
    return p[end];
  if (!strcmp(access, "write"))
    p[end] = 1;
  if (!strcmp(access, "far-read"))
    return p[end + 1000];
  if (!strcmp(access, "underflow"))
    return p[opaque(-1)];
  if (!strcmp(access, "loop"))
    for (size_t i = 0; i <= end; ++i)
      (void)p[i];
}
// READ: FLEXFAT ERROR: out-of-bounds error detected!
// READ: operation = read
// WRITE: FLEXFAT ERROR: out-of-bounds error detected!
// WRITE: operation = write
