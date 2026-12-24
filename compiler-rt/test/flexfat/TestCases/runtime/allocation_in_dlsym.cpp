// RUN: %clangxx -fno-builtin -c %s -o %t.o
// RUN: %clangxx_flexfat %t.o -Wl,--wrap=dlsym -o %t && %run %t

#include "../flexfat_test.h"

extern "C" void *__real_dlsym(void *, const char *);

static unsigned calls;

extern "C" void *__wrap_dlsym(void *handle, const char *name) {
  ++calls;
  void *p = malloc(16);
  memset(p, 7, 16);
  void *result = __real_dlsym(handle, name);
  free(p);
  return result;
}

int main() { assert(calls > 0); }
