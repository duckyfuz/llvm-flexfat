// DEFINE: %{function} =
// DEFINE: %{check} = %run %t %{function} use && \
// DEFINE:   %run %t %{function} unused && \
// DEFINE:   not %run %t %{function} read 2>&1 | FileCheck %s --check-prefix=READ && \
// DEFINE:   not %run %t %{function} write 2>&1 | FileCheck %s --check-prefix=WRITE
// RUN: %clangxx_flexfat -std=c++17 -O0 %s -o %t
// REDEFINE: %{function} = aligned_alloc
// RUN: %{check}
// REDEFINE: %{function} = memalign
// RUN: %{check}
// REDEFINE: %{function} = new
// RUN: %{check}
// REDEFINE: %{function} = new-array
// RUN: %{check}
// REDEFINE: %{function} = new-nothrow
// RUN: %{check}
// RUN: %clangxx_flexfat -std=c++17 -O2 %s -o %t
// REDEFINE: %{function} = aligned_alloc
// RUN: %{check}
// REDEFINE: %{function} = memalign
// RUN: %{check}
// REDEFINE: %{function} = new
// RUN: %{check}
// REDEFINE: %{function} = new-array
// RUN: %{check}
// REDEFINE: %{function} = new-nothrow
// RUN: %{check}

// The compiler must not assume the requested alignment. Otherwise, the constant
// size memset uses instructions that fault on a misaligned address.

#include "../flexfat_test.h"
#include <new>

constexpr size_t kAlignment = 64;
constexpr size_t kSize = 128;

template <typename Allocate, typename Free>
static int test(const char *action, Allocate allocateAligned, Free release) {
  if (!strcmp(action, "use")) {
    char *p = (char *)allocateAligned(kAlignment);
    memset(p, 0x5a, 64);
    char *q = (char *)allocateAligned(opaque(kAlignment));
    memset(q, 0x5a, 64);
    for (char *object : {opaque(p), opaque(q)}) {
      assert(__flexfat_get_offset(address(object)) ==
             slotSize(object) - 1 - kSize);
      assert(usableSize(object) == kSize);
      for (size_t i = 0; i < 64; ++i)
        assert(((volatile char *)object)[i] == 0x5a);
      release(object);
    }
    return 0;
  }
  if (!strcmp(action, "unused")) {
    allocateAligned(kAlignment);
    release(allocateAligned(kAlignment));
    release(allocateAligned(opaque(kAlignment)));
    return 0;
  }
  volatile char *p = (volatile char *)allocateAligned(kAlignment);
  if (!strcmp(action, "read"))
    return p[kSize];
  p[kSize] = 1;
  return 0;
}

int main(int argc, char **argv) {
  const char *function = argv[1], *action = argv[2];
  auto alignedDelete = [](void *p) {
    operator delete(p, std::align_val_t(kAlignment));
  };
  if (!strcmp(function, "aligned_alloc"))
    return test(action, [](size_t a) { return aligned_alloc(a, kSize); }, free);
  if (!strcmp(function, "memalign"))
    return test(action, [](size_t a) { return memalign(a, kSize); }, free);
  if (!strcmp(function, "new"))
    return test(
        action,
        [](size_t a) { return operator new(kSize, std::align_val_t(a)); },
        alignedDelete);
  if (!strcmp(function, "new-array"))
    return test(
        action, [](size_t a) { return new (std::align_val_t(a)) char[kSize]; },
        [](void *p) { operator delete[](p, std::align_val_t(kAlignment)); });
  if (!strcmp(function, "new-nothrow"))
    return test(
        action,
        [](size_t a) {
          return operator new(kSize, std::align_val_t(a), std::nothrow);
        },
        alignedDelete);
  abort();
}
// READ: FLEXFAT ERROR: out-of-bounds error detected!
// READ: operation = read
// WRITE: FLEXFAT ERROR: out-of-bounds error detected!
// WRITE: operation = write
