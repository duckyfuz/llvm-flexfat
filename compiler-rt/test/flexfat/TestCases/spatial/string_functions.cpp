// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat -fno-builtin %{flags} %s -o %t && \
// DEFINE:   not %run %t strdup 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t strndup 2>&1 | FileCheck %s --check-prefix=READ
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

#include "../flexfat_test.h"

int main(int argc, char **argv) {
  char *unterminated = allocate(16);
  size_t size = usableSize(unterminated);
  memset(unterminated, 'x', size);
  if (!strcmp(argv[1], "strdup"))
    opaque(strdup(unterminated));
  if (!strcmp(argv[1], "strndup"))
    opaque(strndup(unterminated, size + 1));
}
// READ: FLEXFAT ERROR: out-of-bounds error detected!
// READ: operation = read
