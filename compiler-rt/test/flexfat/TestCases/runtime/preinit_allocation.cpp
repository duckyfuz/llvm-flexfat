// RUN: %clangxx -fno-builtin -c %s -o %t.o
// RUN: %clangxx %t.o -Wl,--whole-archive %flexfat_runtime -Wl,--no-whole-archive -lpthread -ldl -lrt -lm -o %t
// RUN: %run %t

#include "../flexfat_test.h"

static char *early;

static void allocateBeforeRuntime() {
  early = (char *)malloc(16);
  assert(early);
  memset(early, 42, 16);
  void *aligned;
  assert(!posix_memalign(&aligned, 64, 16));
  free(aligned);
  char *copy = strdup("early");
  assert(!strcmp(copy, "early"));
  free(copy);
}

__attribute__((section(".preinit_array"),
               used)) static void (*preinit)() = allocateBeforeRuntime;

int main() {
  assert(!isManaged(early));
  assert(early[0] == 42);
  free(early);
}
