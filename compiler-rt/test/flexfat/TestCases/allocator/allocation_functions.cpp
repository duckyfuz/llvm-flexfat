// UNSUPPORTED: right-align
// RUN: %clangxx_flexfat -fno-builtin -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fno-builtin -O2 %s -o %t && %run %t

#include "../flexfat_test.h"
#include <errno.h>
#include <new>
#include <unistd.h>

static void check(void *p, size_t size, size_t alignment = 16) {
  assert(isManaged(p));
  assert(untag(p) % alignment == 0);
  assert(usableSize(p) >= size);
  assert(malloc_usable_size(p) == usableSize(p));
  memset(p, 1, size);
}

int main() {
  size_t page = getpagesize();
  void *p = malloc(27);
  check(p, 27);
  free(p);

  p = calloc(9, 3);
  for (size_t i = 0; i < 27; ++i)
    assert(((char *)p)[i] == 0);
  check(p, 27);
  free(p);

  p = realloc(nullptr, 27);
  check(p, 27);
  free(p);

  for (size_t alignment : {(size_t)16, (size_t)256, page, (size_t)1 << 30}) {
    assert(posix_memalign(&p, alignment, 27) == 0);
    check(p, 27, alignment);
    free(p);
  }
  void *unchanged = &page;
  assert(posix_memalign(&unchanged, 3, 27) == EINVAL);
  assert(unchanged == &page);

  p = aligned_alloc(128, 256);
  check(p, 256, 128);
  free(p);
  errno = 0;
  assert(!aligned_alloc(64, 65) && errno == EINVAL);

  p = memalign(512, 27);
  check(p, 27, 512);
  free(p);
  p = valloc(27);
  check(p, 27, page);
  free(p);
  p = pvalloc(27);
  check(p, page, page);
  free(p);

  char *copy = strdup("flexfat");
  assert(!strcmp(copy, "flexfat"));
  check(copy, 8);
  free(copy);
  copy = strndup("flexfat", 4);
  assert(!strcmp(copy, "flex"));
  check(copy, 5);
  free(copy);

  int *object = new int(42);
  assert(*object == 42);
  check(object, sizeof(int));
  delete object;
  object = new (std::nothrow) int[8];
  check(object, 8 * sizeof(int));
  delete[] object;
}
