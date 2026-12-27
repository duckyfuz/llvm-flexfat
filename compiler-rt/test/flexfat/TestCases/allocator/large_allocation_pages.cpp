// UNSUPPORTED: right-align
// RUN: %clangxx_flexfat -fno-builtin -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fno-builtin -O2 %s -o %t && %run %t

#include "../flexfat_test.h"
#include <signal.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

static bool isResident(uintptr_t page) {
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

int main() {
  size_t page = getpagesize();
  size_t request = 256 * page + 1;
  char *p = allocate(request);
  assert(slotSize(p) > request + 2 * page);
  uintptr_t used = untag(p) + 4 * page;
  uintptr_t unrequested = (untag(p) + request + page - 1) / page * page;
  p[4 * page] = 1;
  assert(isResident(used));
  assert(!isAccessible(unrequested));

  free(p);
  assert(!isResident(used));
  assert(!isAccessible(used));

  char *q = allocate(request);
  assert(untag(q) == untag(p));
  assert(q[4 * page] == 0);
  assert(realloc(q, request + 1) == q);
  assert(isAccessible(unrequested));
}
