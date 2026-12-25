// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t store 2>&1 | FileCheck %s --check-prefix=OOB && \
// DEFINE:   not %run %t call 2>&1 | FileCheck %s --check-prefix=OOB && \
// DEFINE:   not %run %t call-underflow 2>&1 | FileCheck %s --check-prefix=OOB && \
// DEFINE:   not %run %t free 2>&1 | FileCheck %s --check-prefix=OOB
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

#include "../flexfat_test.h"

static char *volatile global;

int main(int argc, char **argv) {
  const char *escape = argv[1];
  char *p = allocate(15);
  size_t beyondOnePast = opaque(16);
  if (!strcmp(escape, "store"))
    global = p + beyondOnePast;
  if (!strcmp(escape, "call"))
    opaque(p + beyondOnePast);
  if (!strcmp(escape, "call-underflow"))
    opaque(p - opaque(1));
  if (!strcmp(escape, "free"))
    free(p + beyondOnePast);
}
// OOB: FLEXFAT ERROR: out-of-bounds error detected!
