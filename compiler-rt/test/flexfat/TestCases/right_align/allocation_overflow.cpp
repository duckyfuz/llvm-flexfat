// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t malloc 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t calloc 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t realloc 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t realloc-shrink 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t strdup 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t strndup 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t new 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t new-nothrow 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t posix_memalign 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t memalign 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t valloc 2>&1 | FileCheck %s
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

// Each function returns a 17-byte object whose allocation call is visible to
// the check.

#include "../flexfat_test.h"
#include <new>

int main(int argc, char **argv) {
  const char *function = argv[1];
  size_t end = opaque(17);
  if (!strcmp(function, "malloc"))
    ((volatile char *)malloc(17))[end] = 1;
  if (!strcmp(function, "calloc"))
    ((volatile char *)calloc(17, 1))[end] = 1;
  if (!strcmp(function, "realloc"))
    ((volatile char *)realloc(allocate(1000), 17))[end] = 1;
  if (!strcmp(function, "realloc-shrink"))
    ((volatile char *)realloc(allocate(31), 17))[end] = 1;
  if (!strcmp(function, "strdup"))
    ((volatile char *)strdup("0123456789abcdef"))[end] = 1;
  if (!strcmp(function, "strndup"))
    ((volatile char *)strndup("0123456789abcdefgh", 16))[end] = 1;
  if (!strcmp(function, "new"))
    ((volatile char *)new char[17])[end] = 1;
  if (!strcmp(function, "new-nothrow"))
    ((volatile char *)new (std::nothrow) char[17])[end] = 1;
  if (!strcmp(function, "posix_memalign")) {
    void *p;
    assert(!posix_memalign(&p, 64, 17));
    ((volatile char *)p)[end] = 1;
  }
  if (!strcmp(function, "memalign"))
    ((volatile char *)memalign(64, 17))[end] = 1;
  if (!strcmp(function, "valloc"))
    ((volatile char *)valloc(17))[end] = 1;
}
// CHECK: FLEXFAT ERROR: out-of-bounds error detected!
// CHECK: operation = write
