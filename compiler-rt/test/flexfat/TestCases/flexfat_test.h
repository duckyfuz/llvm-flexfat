#include <assert.h>
#include <initializer_list>
#include <malloc.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

inline uintptr_t slotBase(const volatile void *p) {
  return untag((void *)__flexfat_get_base(address(p)));
}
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
