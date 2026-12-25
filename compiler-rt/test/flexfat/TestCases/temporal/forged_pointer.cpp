// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && \
// DEFINE:   not %run %t removed-tag 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t unallocated-slot 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t tagged-foreign 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t tagged-foreign-runtime 2>&1 | FileCheck %s --check-prefix=READ
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// REDEFINE: %{flags} = -O2
// RUN: %{check}

#include "../flexfat_test.h"

static volatile char *withTag(uintptr_t raw, uintptr_t tag) {
  return opaque((volatile char *)(raw | tag << 56));
}

int main(int argc, char **argv) {
  const char *forgery = argv[1];
  static char foreign;
  free(allocate(23));
  char *p = allocate(23);
  assert(tag(p) == 1);
  if (!strcmp(forgery, "removed-tag"))
    return *withTag(untag(p), 0);
  if (!strcmp(forgery, "unallocated-slot"))
    return *withTag(untag(p) + 100 * slotSize(p), 1);
  if (!strcmp(forgery, "tagged-foreign"))
    return *withTag(untag(&foreign), 1);
  if (!strcmp(forgery, "tagged-foreign-runtime"))
    __flexfat_check_temporal(address(withTag(untag(&foreign), 1)), 1, 0);
}
// READ: FLEXFAT ERROR: temporal violation
// READ: operation = read
// READ: reason = generation mismatch
