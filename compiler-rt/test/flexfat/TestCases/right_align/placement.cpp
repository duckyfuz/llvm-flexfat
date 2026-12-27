// RUN: %clangxx_flexfat -fno-builtin -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -fno-builtin -O2 %s -o %t && %run %t

#include "../flexfat_test.h"
#include <new>
#include <unistd.h>

static void checkPlacement(void *p, size_t request, size_t slot) {
  assert(isManaged(p));
  assert(slotSize(p) == slot);
  uintptr_t base = slotBase(p);
  assert(base % slot == 0);
  assert(untag(p) == base + slot - 1 - request);
  assert(__flexfat_get_offset(address(p)) == slot - 1 - request);
  assert(usableSize(p) == request);
  assert(malloc_usable_size(p) == request);
}

static void check(void *p, size_t request, size_t slot) {
  checkPlacement(p, request, slot);
  memset(p, 1, request);
  free(p);
}

static void checkString(char *copy, size_t length, size_t slot) {
  assert(strlen(copy) == length);
  check(copy, length + 1, slot);
}

static void checkRequest(size_t request, size_t slot) {
  check(malloc(request), request, slot);
  check(calloc(1, request), request, slot);
  check(calloc(request, 1), request, slot);
  check(realloc(nullptr, request), request, slot);
  check(memalign(64, request), request, slot);
  check(valloc(request), request, slot);

  size_t page = getpagesize();
  for (size_t alignment : {(size_t)8, (size_t)64, page, (size_t)1 << 30}) {
    void *p;
    assert(!posix_memalign(&p, alignment, request));
    check(p, request, slot);
  }
  // The other C++ and C functions may round or reject these requests.
  if (request == 0)
    return;
  if (request % 16 == 0) {
    check(aligned_alloc(16, request), request, slot);
    std::align_val_t alignment{16};
    void *p = operator new(request, alignment);
    checkPlacement(p, request, slot);
    operator delete(p, alignment);
    p = operator new[](request, alignment, std::nothrow);
    checkPlacement(p, request, slot);
    operator delete[](p, alignment);
  }

  char *object = new char[request];
  checkPlacement(object, request, slot);
  delete[] object;
  object = new (std::nothrow) char[request];
  checkPlacement(object, request, slot);
  delete[] object;
  void *raw = operator new(request);
  checkPlacement(raw, request, slot);
  operator delete(raw);

  char *source = (char *)malloc(request);
  memset(source, 'x', request);
  // Not terminated inside the object, so only the limit stops strndup.
  if (request > 1)
    checkString(strndup(source, request - 1), request - 1, slot);
  source[request - 1] = 0;
  checkString(strdup(source), request - 1, slot);
  free(source);
}

int main() {
  // A class serves requests from its predecessor's size up to its own size - 1.
  size_t previous = 0;
  while (previous < 1 << 20) {
    void *p = malloc(previous);
    size_t slot = slotSize(p);
    assert(slot > previous && slot % 16 == 0);
    free(p);
    for (size_t request :
         {previous, previous + 1, (previous + slot) / 2, slot - 2, slot - 1})
      checkRequest(request, slot);
    previous = slot;
  }

  // Known geometry, shared by the default and the custom classes.
  checkRequest(0, 16);
  checkRequest(15, 16);
  checkRequest(16, 32);
  checkRequest(17, 32);
  checkRequest(31, 32);
  checkRequest(100000, 131072);
}
