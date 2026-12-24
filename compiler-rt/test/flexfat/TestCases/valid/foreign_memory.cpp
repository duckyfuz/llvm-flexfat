// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

static char global[64];

static void use(char *p) {
  assert(!isManaged(p));
  for (size_t i = 0; i < opaque(64); ++i)
    p[i] = i;
  memmove(p + 1, p, opaque(63));
  assert(p[63] == 62);
}

int main() {
  char stack[64];
  void *mapped = mmap(nullptr, 4096, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  assert(mapped != MAP_FAILED);
  use(opaque(stack));
  use(opaque(global));
  use(opaque((char *)mapped));

  char *heap = allocate(1);
  int null = open("/dev/null", O_WRONLY);
  assert(write(null, heap, 1) == 1);
}
