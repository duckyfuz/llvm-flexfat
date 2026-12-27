// RUN: %clangxx_flexfat -fno-builtin -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fno-builtin -O2 %s -o %t && %run %t

// Argument validation, errno and contents are the same as in the default mode.

#include "../flexfat_test.h"
#include <errno.h>
#include <unistd.h>

int main() {
  void *unchanged = &unchanged;
  void *p = unchanged;
  assert(posix_memalign(&p, opaque(3), 27) == EINVAL && p == unchanged);
  assert(posix_memalign(&p, opaque(4), 27) == EINVAL && p == unchanged);
  assert(posix_memalign(&p, 64, opaque(SIZE_MAX)) == ENOMEM);
  errno = 0;
  assert(!memalign(opaque(3), 27) && errno == EINVAL);
  errno = 0;
  assert(!aligned_alloc(64, 65) && errno == EINVAL);
  errno = 0;
  assert(!pvalloc(opaque(SIZE_MAX)) && errno == ENOMEM);
  errno = 0;
  assert(!malloc(opaque(SIZE_MAX)) && errno == ENOMEM);

  // pvalloc still rounds the size, but does not align the result.
  size_t page = getpagesize();
  for (size_t request : {(size_t)0, (size_t)27, page}) {
    p = pvalloc(request);
    assert(usableSize(p) == page);
    assert(__flexfat_get_offset(address(p)) == slotSize(p) - 1 - page);
    memset(p, 1, page);
    free(p);
  }

  // calloc clears exactly the object, even in a reused slot.
  for (size_t size : {27, 5000, 100000}) {
    char *dirty = allocate(size);
    memset(dirty, 1, size);
    free(dirty);
    char *clean = (char *)calloc(size, 1);
    assert(untag(clean) == untag(dirty));
    for (size_t i = 0; i < size; ++i)
      assert(clean[i] == 0);
    free(clean);
  }

  char *copy = strdup("flexfat");
  assert(!strcmp(copy, "flexfat") && usableSize(copy) == 8);
  char *shorter = strndup(copy, 4);
  assert(!strcmp(shorter, "flex") && usableSize(shorter) == 5);
  free(shorter);
  free(copy);
}
