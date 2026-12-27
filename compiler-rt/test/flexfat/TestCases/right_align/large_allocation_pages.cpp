// RUN: %clangxx_flexfat -fno-builtin -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fno-builtin -O2 %s -o %t && %run %t

#include "../flexfat_test.h"
#include <signal.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

static bool isResident(uintptr_t raw) {
  uintptr_t page = raw / getpagesize() * getpagesize();
  unsigned char resident;
  assert(!mincore((void *)page, getpagesize(), &resident));
  return resident & 1;
}

__attribute__((noinline, disable_sanitizer_instrumentation)) static bool
isAccessible(uintptr_t raw) {
  pid_t child = fork();
  if (!child) {
    rlimit noCoreDump = {0, 0};
    setrlimit(RLIMIT_CORE, &noCoreDump);
    signal(SIGSEGV, SIG_DFL);
    (void)*(volatile char *)raw;
    _exit(0);
  }
  int status;
  assert(waitpid(child, &status, 0) == child);
  return WIFEXITED(status);
}

static char *allocateAndUse(size_t request) {
  char *p = allocate(request);
  assert(untag(p) == slotBase(p) + slotSize(p) - 1 - request);
  memset(p, 1, request);
  assert(p[0] == 1 && p[request / 2] == 1 && p[request - 1] == 1);
  assert(isAccessible(untag(p) + request));
  return p;
}

// Large slots are fresh, reused after a free, and freed without being touched.
static void checkRequest(size_t request) {
  char *p = allocateAndUse(request);
  char *neighbor = allocateAndUse(request);
  free(p);
  neighbor[0] = neighbor[request - 1] = 2;
  char *q = allocateAndUse(request);
  assert(untag(q) == untag(p));
  free(q);
  free(neighbor);

  char *untouched[4];
  for (char *&u : untouched)
    u = allocate(request);
  for (char *u : untouched)
    free(u);
  for (char *&u : untouched)
    u = allocateAndUse(request);
  for (char *u : untouched)
    free(u);
}

int main() {
  size_t page = getpagesize();
  for (size_t request :
       {page - 1, page, page + 1, 2 * page - 1, 2 * page, 2 * page + 1,
        3 * page - 1, 3 * page, 3 * page + 1, 4 * page - 1, 4 * page,
        5 * page + 7, 16 * page - 1, 16 * page, 100 * page + 13, 256 * page + 1,
        512 * page - 2, 512 * page - 1})
    checkRequest(request);

  // One slot holds objects that start on different pages.
  size_t small = 256 * page + 1;
  size_t large = 511 * page + 1;
  char *p = allocateAndUse(small);
  size_t slot = slotSize(p);
  uintptr_t base = slotBase(p);
  assert(slot == 512 * page);
  for (size_t request : {large, small, slot - 1, small, large}) {
    free(p);
    p = allocateAndUse(request);
    assert(slotBase(p) == base);
  }

  // The last slot of the largest class ends at the end of its region.
  size_t largest = (1ULL << 30) - 1;
  uintptr_t end = 0;
  for (char *q = allocate(largest); isManaged(q); q = allocate(largest)) {
    q[0] = q[largest - 1] = 1;
    end = untag(q) + largest + 1;
  }
  assert(end && end % (1ULL << 32) == 0);

  // Free returns the pages in the middle of the object to the system.
  uintptr_t middle = untag(p) + 100 * page;
  assert(isResident(middle));
  free(p);
  assert(!isResident(middle));
  assert(!isAccessible(middle));
}
