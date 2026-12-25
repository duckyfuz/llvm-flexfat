// RUN: %clangxx_flexfat -O0 -S -emit-llvm %S/Inputs/undefined-pointer.ll -o %t.ll
// RUN: sed 's/\[ undef,/[ inttoptr (i64 -1 to ptr),/' %t.ll > %t.defined.ll
// RUN: %clangxx -c %t.defined.ll -o %t.stores.o
// RUN: %clangxx_flexfat %s %t.stores.o -o %t
// RUN: %run %t loop-undef
// RUN: %run %t loop-valid
// RUN: %run %t derived-undef
// RUN: %run %t derived-valid
// RUN: not %run %t loop-out-of-bounds 2>&1 | FileCheck %s
// RUN: not %run %t derived-out-of-bounds 2>&1 | FileCheck %s

#include <string.h>

extern "C" void loop_spill(void **slot, unsigned long offset, bool defined);
extern "C" void derived_spill(void **slot, unsigned long offset, bool defined);

int main(int argc, char **argv) {
  bool loop = !strncmp(argv[1], "loop", 4);
  bool defined = !strstr(argv[1], "undef");
  unsigned long offset = strstr(argv[1], "out-of-bounds") ? 256 : 1;
  void *slot;
  (loop ? loop_spill : derived_spill)(&slot, offset, defined);
}
// CHECK: FLEXFAT ERROR: out-of-bounds error detected!
