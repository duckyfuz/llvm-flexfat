// RUN: %clangxx_flexfat -fno-builtin -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fno-builtin -O2 %s -o %t && %run %t

#include "../flexfat_test.h"
#include <unistd.h>

static void checkPlacement(char *p, size_t size) {
  assert(isManaged(p));
  assert(slotSize(p) > size);
  assert(__flexfat_get_offset(address(p)) == slotSize(p) - 1 - size);
  assert(usableSize(p) == size);
}

static void fill(char *p, size_t size) {
  for (size_t i = 0; i < size; ++i)
    p[i] = i % 251;
}

static void checkContents(char *p, size_t size) {
  for (size_t i = 0; i < size; ++i)
    assert(p[i] == (char)(i % 251));
}

static void resize(char *p, size_t from, size_t to) {
  checkPlacement(p, from);
  fill(p, from);
  p = (char *)realloc(p, to);
  assert(p);
  checkPlacement(p, to);
  checkContents(p, from < to ? from : to);
  fill(p, to);
  checkContents(p, to);
  free(p);
}

int main() {
  // The first two rows stay in one class, for both the default and the custom
  // sizes. The slots of the second row have separately protected pages.
  size_t sizes[][4] = {
      {16, 17, 30, 31}, {65536, 70000, 100000, 131071}, {1, 100, 5000, 300000}};
  for (auto &row : sizes)
    for (size_t from : row)
      for (size_t to : row) {
        resize(allocate(from), from, to);
        void *aligned;
        assert(!posix_memalign(&aligned, 64, from));
        resize((char *)aligned, from, to);
      }

  // Repeatedly resize one object.
  char *p = allocate(131071);
  fill(p, 131071);
  for (size_t size = 131071; size > 65536; size -= 4999) {
    p = (char *)realloc(p, size);
    checkPlacement(p, size);
    checkContents(p, size);
  }
  free(p);

  p = allocate(23);
  fill(p, 23);
  assert(!realloc(p, opaque(SIZE_MAX)));
  checkPlacement(p, 23);
  checkContents(p, 23);

  // As in the default mode, size zero allocates a new object and keeps p.
  char *separate = (char *)realloc(p, 0);
  assert(untag(separate) != untag(p));
  checkPlacement(separate, 0);
  checkPlacement(p, 23);
  checkContents(p, 23);
  free(separate);
  free(p);
}
