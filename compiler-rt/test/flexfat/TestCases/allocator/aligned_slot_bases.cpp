// UNSUPPORTED: right-align
// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat -fno-builtin %{flags} %s -o %t && %run %t
// DEFINE: %{unchecked} = %clangxx_flexfat -fno-builtin %{flags} \
// DEFINE:   -fno-sanitize-flexfat-check-interior-free %s -o %t && %run %t offset
// REDEFINE: %{flags} = -O0
// RUN: %{check}
// RUN: %if custom-sizes %{ %{unchecked} %}
// REDEFINE: %{flags} = -O2
// RUN: %{check}
// RUN: %if custom-sizes %{ %{unchecked} %}

#include "../flexfat_test.h"

static char *allocateAligned(size_t size, size_t alignment) {
  char *p = opaque((char *)memalign(alignment, opaque(size)));
  assert(isManaged(p));
  assert(untag(p) % alignment == 0);
  if (size)
    p[0] = p[opaque(size - 1)] = 1;
  if (size < alignment)
    memset(p, 1, alignment - 1);
  return p;
}

static void checkSlotBases(size_t size, size_t alignment, size_t slot = 0) {
  char *live[4];
  for (char *&p : live) {
    p = allocateAligned(size, alignment);
    assert(__flexfat_get_offset(address(p)) == 0);
    assert(slotSize(p) % alignment == 0 && slotSize(p) > size);
    assert(!slot || slotSize(p) == slot);
  }
  for (char *p : live)
    free(p);
}

// Without interior-free checks, aligned pointers can be inside their slots.
static void checkOffsets() {
  char *live[8];
  bool offset = false;
  for (char *&p : live) {
    p = allocateAligned(5000, 4096);
    assert(slotSize(p) == 10240);
    offset |= __flexfat_get_offset(address(p)) != 0;
  }
  assert(offset);
  for (char *p : live)
    free(p);
}

int main(int argc, char **argv) {
  if (argc > 1) {
    checkOffsets();
    return 0;
  }
  for (size_t a = 32; a <= 65536; a *= 2)
    for (size_t size : {(size_t)0, (size_t)1, a - 1, a, a + 1, 2 * a - 1, 2 * a,
                        3 * a + 1})
      checkSlotBases(size, a);

  checkSlotBases(100, 64, 128);
  checkSlotBases(5000, 4096, 8192);
  checkSlotBases(4096, 4096, 8192);
  checkSlotBases(50, 256, 256);

  struct alignas(256) Object {
    char data[300];
  };
  Object *object = opaque(new Object);
  assert(untag(object) % 256 == 0);
  assert(__flexfat_get_offset(address(object)) == 0);
  delete object;
}
