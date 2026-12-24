// RUN: %clangxx_flexfat -fno-builtin -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fno-builtin -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

static constexpr size_t kLargestRequest = (1ULL << 30) - 1;

int main() {
  char *p = allocate(175);
  memset(p, 7, 175);

  void *managed[512];
  size_t count = 0;
  char *system = allocate(kLargestRequest);
  while (isManaged(system)) {
    assert(count < 512);
    managed[count++] = system;
    system = allocate(kLargestRequest);
  }
  assert(count > 0);
  system[kLargestRequest - 1] = 1;
  free(system);

  char *moved = (char *)realloc(p, kLargestRequest);
  assert(moved && !isManaged(moved));
  assert(moved[0] == 7 && moved[174] == 7);
  free(moved);

  while (count > 0)
    free(managed[--count]);
  p = allocate(kLargestRequest);
  assert(isManaged(p));
  free(p);

  p = (char *)malloc(opaque(64ULL << 30));
  assert(!isManaged(p));
  free(p);
}
