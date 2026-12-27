// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t
// RUN: %clangxx_flexfat -DREPLACE_NEW -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -DREPLACE_NEW -O2 %s -o %t && %run %t

// Zeroing a new object must not assume the usual alignment of operator new.

#include "../flexfat_test.h"
#include <new>

#ifdef REPLACE_NEW
static unsigned calls;

__attribute__((noinline)) static void *countedAllocation(size_t size) {
  ++calls;
  return malloc(size);
}

void *operator new(size_t size) { return countedAllocation(size); }
void *operator new[](size_t size) { return countedAllocation(size); }
void operator delete(void *p) noexcept { free(p); }
void operator delete[](void *p) noexcept { free(p); }
void operator delete(void *p, size_t) noexcept { free(p); }
void operator delete[](void *p, size_t) noexcept { free(p); }
// The ordinary operators must stay selected for these types.
void *operator new(size_t, std::align_val_t) { abort(); }
void *operator new[](size_t, std::align_val_t) { abort(); }
#endif

template <size_t N> struct Bytes {
  char bytes[N];
};
template <size_t N> struct Words {
  uint64_t words[N];
};

static void check(void *object, size_t size) {
  assert(__flexfat_get_offset(address(object)) == slotSize(object) - 1 - size);
  assert(usableSize(object) == size);
  // Read bytes, since the object is misaligned.
  for (size_t i = 0; i < size; ++i)
    assert(((volatile char *)object)[i] == 0);
}

template <typename T> static void checkType() {
  // The new objects reuse these dirty slots.
  for (size_t size : {sizeof(T), 4 * sizeof(T)}) {
    char *dirty = allocate(size);
    memset(dirty, 0xff, size);
    free(dirty);
  }
#ifdef REPLACE_NEW
  unsigned before = calls;
#endif
  T *object = opaque(new T());
  check(object, sizeof(T));
  T *array = opaque(new T[4]());
  check(array, 4 * sizeof(T));
  T *sized = opaque(new T[opaque(3)]());
  check(sized, 3 * sizeof(T));
#ifdef REPLACE_NEW
  assert(calls == before + 3);
#endif
  delete object;
  delete[] array;
  delete[] sized;
}

int main() {
  checkType<Bytes<16>>();
  checkType<Bytes<17>>();
  checkType<Bytes<100>>();
  checkType<Words<2>>();
  checkType<Words<5>>();
  checkType<Words<32>>();
}
