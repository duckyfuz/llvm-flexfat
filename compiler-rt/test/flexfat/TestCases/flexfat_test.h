#include <assert.h>
#include <initializer_list>
#include <malloc.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern "C" {
uintptr_t __flexfat_get_base(uintptr_t);
uintptr_t __flexfat_get_size(uintptr_t);
uintptr_t __flexfat_get_offset(uintptr_t);
uintptr_t __flexfat_get_usable_size(uintptr_t);
void __flexfat_check_temporal(uintptr_t, uintptr_t, int);
}

template <typename T> __attribute__((noinline)) T opaque(T value) {
  asm volatile("" : "+r"(value) : : "memory");
  return value;
}

inline uintptr_t address(const volatile void *p) { return (uintptr_t)p; }
inline uintptr_t untag(const volatile void *p) { return address(p) << 8 >> 8; }
inline unsigned tag(const volatile void *p) { return address(p) >> 56; }

inline size_t slotSize(const volatile void *p) {
  return __flexfat_get_size(address(p));
}
inline size_t usableSize(const volatile void *p) {
  return __flexfat_get_usable_size(address(p));
}
inline bool isManaged(const volatile void *p) {
  return __flexfat_get_base(address(p)) != 0;
}

inline char *allocate(size_t size) {
  char *p = opaque((char *)malloc(opaque(size)));
  assert(p);
  return p;
}

const int SegfaultStatus = 42;
struct ChildResult {
  int status;
  char errors[8192]; // Its standard error output.
};

// Runs a function that may report an error, crash, or never return.
template <typename Function> ChildResult runInChild(Function function) {
  ChildResult result = {};
  int fds[2];
  fflush(stdout);
  if (pipe(fds))
    abort();
  pid_t child = fork();
  if (!child) {
    dup2(fds[1], 2);
    close(fds[0]);
    close(fds[1]);
    // Exit at once: a core dump of the allocator's regions takes seconds.
    signal(SIGSEGV, [](int) { _exit(SegfaultStatus); });
    signal(SIGBUS, [](int) { _exit(SegfaultStatus); });
    alarm(20);
    function();
    _exit(0);
  }
  close(fds[1]);
  char *end = result.errors;
  for (ssize_t n;
       (n = read(fds[0], end,
                 result.errors + sizeof(result.errors) - 1 - end)) > 0;)
    end += n;
  close(fds[0]);
  waitpid(child, &result.status, 0);
  return result;
}
