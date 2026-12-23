// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat -fno-builtin %{flags} %s -o %t && \
// DEFINE:   not %run %t memcpy 2>&1 | FileCheck %s --check-prefixes=CHECK,WRITE && \
// DEFINE:   not %run %t memmove 2>&1 | FileCheck %s --check-prefixes=CHECK,READ && \
// DEFINE:   not %run %t memset 2>&1 | FileCheck %s --check-prefixes=CHECK,WRITE
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
  char *dst = (char *)malloc(15);
  char *src = strdup("ABCDEFGHIJKLMNOPQRS");
  if (!dst || !src || argc != 2)
    return 1;

  // CHECK: FLEXFAT ERROR: out-of-bounds error detected!
  // WRITE: operation = write
  // READ: operation = read
  // CHECK: size      = 15
  // CHECK: overflow  = +2
  size_t size = 15 + argc; // 17
  if (!strcmp(argv[1], "memcpy"))
    memcpy(dst, src, size);
  else if (!strcmp(argv[1], "memmove"))
    memmove(dst, dst + 4, size - 4); // Only the source is out of bounds.
  else
    memset(dst, 'A', size);

  free(dst);
  free(src);
  return 0;
}
