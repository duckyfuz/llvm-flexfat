// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat -pthread %{flags} %s -o %t && \
// DEFINE:   not %run %t read 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t write 2>&1 | FileCheck %s --check-prefix=WRITE && \
// DEFINE:   not %run %t reused-slot 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t delete 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t delete-array 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t realloc 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t other-thread 2>&1 | FileCheck %s --check-prefix=READ
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O1
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}
// REDEFINE: %{flags} = -O3
// RUN: %{check}
// REDEFINE: %{flags} = -Os
// RUN: %{check}
// REDEFINE: %{flags} = -Oz
// RUN: %{check}

#include "../flexfat_test.h"
#include <pthread.h>

static void *release(void *p) {
  free(p);
  return nullptr;
}

int main(int argc, char **argv) {
  const char *bug = argv[1];
  volatile char *p = allocate(23);
  if (!strcmp(bug, "read")) {
    free((void *)p);
    return *p;
  }
  if (!strcmp(bug, "write")) {
    free((void *)p);
    *p = 1;
  }
  if (!strcmp(bug, "reused-slot")) {
    free((void *)p);
    char *q = allocate(23);
    assert(untag(q) == untag(p));
    *q = 1;
    return *p;
  }
  if (!strcmp(bug, "delete")) {
    volatile char *object = opaque(new char(1));
    delete object;
    return *object;
  }
  if (!strcmp(bug, "delete-array")) {
    volatile char *array = opaque(new char[8]);
    delete[] array;
    return array[4];
  }
  if (!strcmp(bug, "realloc")) {
    opaque(realloc((void *)p, 1000));
    return *p;
  }
  if (!strcmp(bug, "other-thread")) {
    pthread_t thread;
    assert(!pthread_create(&thread, nullptr, release, (void *)p));
    assert(!pthread_join(thread, nullptr));
    return *p;
  }
}
// READ: FLEXFAT ERROR: temporal violation
// READ: operation = read
// READ: reason = generation mismatch
// WRITE: FLEXFAT ERROR: temporal violation
// WRITE: operation = write
// WRITE: reason = generation mismatch
