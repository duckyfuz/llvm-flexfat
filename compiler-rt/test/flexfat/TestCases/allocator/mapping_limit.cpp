// Many slots must not exhaust vm.max_map_count, and reaching that limit must
// not abort the program.
// RUN: %clangxx_flexfat -fno-builtin -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fno-builtin -O2 %s -o %t && %run %t

#include "../flexfat_test.h"
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static int countMappings() {
  FILE *file = fopen("/proc/self/maps", "r");
  assert(file);
  int count = 0;
  for (int c; (c = fgetc(file)) != EOF;)
    count += c == '\n';
  fclose(file);
  return count;
}

static void checkManySlots(size_t size) {
  static char *slots[1000];
  int before = countMappings();
  for (char *&p : slots) {
    p = allocate(size);
    p[0] = p[size - 1] = 1;
  }
  assert(countMappings() < before + 100);
  // Free every other slot first, so that freed and live slots alternate.
  for (int start = 0; start < 2; ++start) {
    for (int i = start; i < 1000; i += 2)
      free(slots[i]);
    assert(countMappings() < before + 100);
  }
}

// Split mappings until the kernel refuses. Returns false if that needs too many.
static bool exhaustMappings() {
  size_t page = getpagesize();
  size_t pages = 400000;
  char *p = (char *)mmap(nullptr, pages * page, PROT_NONE,
                         MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  assert(p != MAP_FAILED);
  for (size_t i = 1; i < pages; i += 2)
    if (mprotect(p + i * page, page, PROT_READ))
      return true;
  return false;
}

int main() {
  size_t page = getpagesize();
  checkManySlots(3 * page);
  checkManySlots(5 * page);
  checkManySlots(300000);

  size_t large = (3 << 20) + 1;
  char *reused = allocate(large);
  char *freed = allocate(large);
  char *live = allocate(large);
  char *grown = allocate(large);
  live[large - 1] = 1;
  grown[0] = 2;
  free(reused);
  if (!exhaustMappings())
    return 0;

  // Freed pages can no longer be blocked. Once the free list is empty, new
  // slots cannot be made accessible and the system allocator takes over.
  free(freed);
  char *held[4];
  for (char *&p : held)
    if ((p = opaque((char *)malloc(large))))
      memset(p, 3, large);
  assert(!held[3] || !isManaged(held[3]));
  for (char *p : held)
    free(p);

  // Growing in place may fail, but must leave the object intact.
  if (char *p = opaque((char *)realloc(grown, large + page)))
    grown = p;
  assert(grown[0] == 2);
  assert(live[large - 1] == 1);
  free(grown);
  free(live);
}
