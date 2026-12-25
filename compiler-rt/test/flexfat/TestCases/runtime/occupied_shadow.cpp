// REQUIRES: tbi-shadow || tbi-packed-shadow
// RUN: %clangxx -c %s -o %t.o
// RUN: %clangxx %t.o -Wl,--whole-archive %flexfat_runtime -Wl,--no-whole-archive -lpthread -ldl -lrt -lm -o %t
// RUN: not %run %t 2>&1 | FileCheck %s

#include <sys/mman.h>
#include <unistd.h>

static void occupyShadow() {
  void *shadow = (void *)0x200000000000;
  if (mmap(shadow, 4096, PROT_READ | PROT_WRITE,
           MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != shadow)
    _exit(0);
}

__attribute__((section(".preinit_array"),
               used)) static void (*preinit)() = occupyShadow;

int main() {}
// CHECK: FLEXFAT initialization failed: fixed temporal shadow
