// DEFINE: %{flags} =
// DEFINE: %{size} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t visible-read %{size} 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t visible-write %{size} 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t opaque-read %{size} 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t opaque-write %{size} 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t reloaded-read %{size} 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t loop %{size} 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t escape %{size} 2>&1 | FileCheck %s --check-prefix=READ
// REDEFINE: %{flags} = -O0
// REDEFINE: %{size} = 1
// RUN: %{check}
// REDEFINE: %{size} = 17
// RUN: %{check}
// REDEFINE: %{size} = 100
// RUN: %{check}
// REDEFINE: %{size} = 5000
// RUN: %{check}
// REDEFINE: %{size} = 100000
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// REDEFINE: %{size} = 1
// RUN: %{check}
// REDEFINE: %{size} = 17
// RUN: %{check}
// REDEFINE: %{size} = 100
// RUN: %{check}
// REDEFINE: %{size} = 5000
// RUN: %{check}
// REDEFINE: %{size} = 100000
// RUN: %{check}

#include "../flexfat_test.h"

static volatile char *volatile global;

int main(int argc, char **argv) {
  const char *access = argv[1];
  size_t size = atoi(argv[2]);
  volatile char *p = (volatile char *)malloc(size);
  assert(p);
  if (!strcmp(access, "visible-read"))
    return p[size];
  if (!strcmp(access, "visible-write"))
    p[size] = 1;
  global = p;
  if (!strcmp(access, "reloaded-read"))
    return global[size];
  if (!strcmp(access, "loop"))
    for (size_t i = 0; i <= size; ++i)
      (void)p[i];
  if (!strcmp(access, "escape"))
    global = p + size + 1;
  volatile char *hidden = opaque(p);
  if (!strcmp(access, "opaque-read"))
    return hidden[size];
  if (!strcmp(access, "opaque-write"))
    hidden[size] = 1;
}
// READ: FLEXFAT ERROR: out-of-bounds error detected!
// READ: operation = read
// WRITE: FLEXFAT ERROR: out-of-bounds error detected!
// WRITE: operation = write
