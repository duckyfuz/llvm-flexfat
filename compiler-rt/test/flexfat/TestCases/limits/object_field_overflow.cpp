// RUN: %clangxx_flexfat -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -O2 %s -o %t && %run %t

#include "../flexfat_test.h"

struct Object {
  char buffer[8];
  char next[8];
};

int main() {
  Object *object = opaque(new Object());
  object->buffer[opaque(8)] = 1;
  assert(object->next[0] == 1);
}
