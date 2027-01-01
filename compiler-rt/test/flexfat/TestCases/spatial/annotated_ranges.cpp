// The address of an annotated field is the result of a call, so its slot is
// recovered from that address. It need not be the slot of the pointer that the
// address was computed from. Accesses must not be checked together with the
// slot of that pointer.
//
// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   %run %t loop global 40 && \
// DEFINE:   %run %t loop heap 40 && \
// DEFINE:   %run %t loop same 40 && \
// DEFINE:   %run %t group global 0 && \
// DEFINE:   %run %t group heap 0 && \
// DEFINE:   %run %t group same 0 && \
// DEFINE:   not %run %t loop global 4096 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t loop heap 4096 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t loop same 4096 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t group global 4096 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t group heap 4096 2>&1 | FileCheck %s && \
// DEFINE:   not %run %t group same 4096 2>&1 | FileCheck %s
// RUN: %{check}
// REDEFINE: %{flags} = -O1
// RUN: %{check}
// REDEFINE: %{flags} = -O3
// RUN: %{check}
// REDEFINE: %{flags} = -O3 -fno-sanitize-flexfat-loop-range-checks
// RUN: %{check}

#include "../flexfat_test.h"

// CHECK: out-of-bounds
// CHECK: operation = read

struct Annotated {
  char bytes[40] __attribute__((annotate("")));
};

// The offset is separate because passing a pointer to another object is itself
// an error, which would hide the checks of the accesses.
__attribute__((noinline)) static long loop(char *base, long offset, long n) {
  char *p = ((Annotated *)(base + offset))->bytes;
  long sum = 0;
  for (long i = 0; i < n; i++)
    sum = sum * 3 + p[i];
  return sum;
}

__attribute__((noinline)) static long group(char *base, long offset, long i) {
  char *p = ((Annotated *)(base + offset))->bytes;
  return p[i] + 3 * p[i + 1] + 5 * p[i + 3];
}

static char global[64];

int main(int argc, char **argv) {
  assert(argc == 4);
  char *object = allocate(sizeof(Annotated));
  memset(object, 1, sizeof(Annotated));
  char *base = !strcmp(argv[2], "global") ? global
               : !strcmp(argv[2], "heap") ? allocate(5000)
                                          : object;
  long offset = opaque(address(object)) - opaque(address(base));
  auto *run = !strcmp(argv[1], "loop") ? loop : group;
  opaque(run(base, offset, atol(argv[3])));
}
