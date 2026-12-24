// RUN: %clangxx_flexfat -O2 -DLIBRARY -fPIC -shared %s -o %t.so
// RUN: %clangxx_flexfat -O2 %s %t.so -o %t
// RUN: %run %t valid
// RUN: not %run %t stale 2>&1 | FileCheck %s

#include "../flexfat_test.h"

int readInLibrary(int *p);

#ifdef LIBRARY
int readInLibrary(int *p) { return *p; }
#else
int main(int argc, char **argv) {
  int *p = opaque((int *)malloc(sizeof(int)));
  *p = 0;
  if (!strcmp(argv[1], "stale"))
    free(p);
  return readInLibrary(p);
}
#endif
// CHECK: FLEXFAT ERROR: temporal violation
// CHECK: operation = read
