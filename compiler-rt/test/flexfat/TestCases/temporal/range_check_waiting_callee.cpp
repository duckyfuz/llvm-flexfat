// A function that only reads memory can wait for another thread, which frees the
// object. One tag check before the loop or the group would miss that.
//
// RUN: %clangxx_flexfat -O1 -DLIBRARY -c %s -o %t.library.o
// RUN: %clangxx_flexfat -O1 -pthread %s %t.library.o -o %t.O1
// RUN: not %run %t.O1 pure-loop 2>&1 | FileCheck %s
// RUN: not %run %t.O1 pure-group 2>&1 | FileCheck %s
// RUN: not %run %t.O1 asm-loop 2>&1 | FileCheck %s
// RUN: %clangxx_flexfat -O2 -pthread %s %t.library.o -o %t.O2
// RUN: not %run %t.O2 pure-loop 2>&1 | FileCheck %s
// RUN: not %run %t.O2 pure-group 2>&1 | FileCheck %s
// RUN: not %run %t.O2 asm-loop 2>&1 | FileCheck %s

// CHECK: temporal violation
// CHECK: operation = write

int wait_pure(const int *flag, int i) __attribute__((pure));

#ifdef LIBRARY
int wait_pure(const int *flag, int i) {
  while (!__atomic_load_n(flag, __ATOMIC_ACQUIRE))
    ;
  return i;
}
#else
#include "../flexfat_test.h"
#include <pthread.h>
#include <unistd.h>

static int ready;
int result;

// LLVM infers that this only reads memory.
__attribute__((noinline)) static int wait_asm(const int *flag, int i) {
  int value;
  asm("1: ldar %w0, [%1]\n cbz %w0, 1b" : "=&r"(value) : "r"(flag), "m"(*flag));
  return value + i;
}

__attribute__((noinline)) static void pure_loop(int *p, const int *flag,
                                                int n) {
  for (int i = 0; i < n; i++)
    p[i] = wait_pure(flag, i);
}

__attribute__((noinline)) static void pure_group(int *p, const int *flag,
                                                 int n) {
  p[0] = n;
  // Without this store, LLVM may move the call behind the check of the next one.
  result = wait_pure(flag, n);
  p[1] = result;
}

__attribute__((noinline)) static void asm_loop(int *p, const int *flag, int n) {
  for (int i = 0; i < n; i++)
    p[i] = wait_asm(flag, i);
}

static void *release(void *p) {
  usleep(100000);
  free(p);
  __atomic_store_n(&ready, 1, __ATOMIC_RELEASE);
  return nullptr;
}

int main(int argc, char **argv) {
  int *p = (int *)allocate(100);
  pthread_t thread;
  if (pthread_create(&thread, nullptr, release, p))
    return 0;
  if (!strcmp(argv[1], "pure-loop"))
    pure_loop(p, &ready, opaque(25));
  if (!strcmp(argv[1], "pure-group"))
    pure_group(p, &ready, opaque(25));
  if (!strcmp(argv[1], "asm-loop"))
    asm_loop(p, &ready, opaque(25));
  pthread_join(thread, nullptr);
}
#endif
