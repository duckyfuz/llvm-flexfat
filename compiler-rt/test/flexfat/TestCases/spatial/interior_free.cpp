// UNSUPPORTED: custom-sizes
// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t free 2>&1 | FileCheck %s --check-prefix=FREE && \
// DEFINE:   not %run %t aligned 2>&1 | FileCheck %s --check-prefix=FREE && \
// DEFINE:   not %run %t realloc 2>&1 | FileCheck %s --check-prefix=REALLOC && \
// DEFINE:   not %run %t realloc-zero 2>&1 | FileCheck %s --check-prefix=REALLOC
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

#include "../flexfat_test.h"

int main(int argc, char **argv) {
  const char *bug = argv[1];
  char *p = !strcmp(bug, "aligned") ? (char *)memalign(256, 273) : allocate(64);
  if (!strncmp(bug, "realloc", 7))
    opaque(realloc(opaque(p + 16), strcmp(bug, "realloc") ? 0 : 64));
  free(opaque(p + 16));
}
// FREE: FLEXFAT ERROR: interior free
// FREE-NEXT: operation = free
// REALLOC: FLEXFAT ERROR: interior free
// REALLOC-NEXT: operation = realloc
