// REQUIRES: custom-sizes
// Every access to a slot that crosses the end of its region is an error, whatever
// the tag. This includes accesses that are checked together.
//
// RUN: %clangxx_flexfat -O0 %s -o %t
// RUN: %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t
// RUN: %run %t
// RUN: %clangxx_flexfat -O2 -fno-sanitize-flexfat-loop-range-checks %s -o %t
// RUN: %run %t

#include "../flexfat_test.h"

static constexpr uintptr_t kRegionSize = 1ULL << 38;

// Returns an address with three more bytes of the same slot after it.
static uintptr_t incompleteSlot(bool atEnd) {
  for (size_t size = 33;; size += 16) {
    char *p = allocate(size);
    uintptr_t start = untag(p) / kRegionSize * kRegionSize;
    uintptr_t end = start + kRegionSize;
    // The last byte of a slot is reserved.
    if (atEnd && end % slotSize(p) > 4)
      return end - 4;
    if (!atEnd && start % slotSize(p) && slotSize(p) - start % slotSize(p) > 4)
      return start;
  }
}

#define ACCESSES __attribute__((noinline)) static int

ACCESSES runtime(char *p, long) {
  __flexfat_check_temporal(address(p), 1, 0);
  return 0;
}
ACCESSES single(char *p, long) { return *p; }
ACCESSES loop(char *p, long n) {
  int sum = 0;
  for (long i = 0; i < n; i++)
    sum = sum * 3 + p[i];
  return sum;
}
ACCESSES release(void *p, long i) {
  if (i == 100)
    free(p);
  return i;
}
ACCESSES loop_with_call(char *p, long n) {
  int sum = 0;
  for (long i = 0; i < n; i++)
    sum = sum * 3 + p[i] + release(nullptr, i);
  return sum;
}
ACCESSES block(char *p, long) {
  p[2] = 1;
  return p[0] + 3 * p[1];
}

struct {
  int (*run)(char *, long);
  long n;
  const char *operation; // Of the error, if any.
} cases[] = {{runtime, 0, "read"}, {single, 0, "read"},
             {loop, 3, "read"},    {loop_with_call, 3, "read"},
             {block, 0, "write"},  {loop, 0, nullptr}};

int main() {
  for (bool atEnd : {false, true}) {
    uintptr_t raw = incompleteSlot(atEnd);
    for (uintptr_t tag : {0, 1})
      for (auto &c : cases) {
        char *forged = opaque((char *)(raw | tag << 56));
        ChildResult child = runInChild([&] { opaque(c.run(forged, c.n)); });
        char operation[10] = "";
        const char *report = strstr(child.errors, "temporal violation");
        if (report)
          sscanf(report, "%*[^=]= %9[a-z]", operation);
        assert(!report == !c.operation && !child.status == !c.operation);
        assert(!report || !strcmp(operation, c.operation));
        assert(
            !report ||
            strstr(report, "metadata = unavailable (invalid slot geometry)"));
      }
  }
}
