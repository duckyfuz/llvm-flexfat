// DEFINE: %{flags} =
// DEFINE: %{check} = %clangxx_flexfat %{flags} %s -o %t && not %run %t 2>&1 | FileCheck %s
// REDEFINE: %{flags} = -O0 -DOP="memcpy(dst,payload,32)"
// RUN: %{check}
// REDEFINE: %{flags} = -O2 -DOP="memcpy(dst,payload,32)"
// RUN: %{check}
// REDEFINE: %{flags} = -O0 -DOP="memset(dst,0,32)"
// RUN: %{check}
// REDEFINE: %{flags} = -O2 -DOP="memset(dst,0,32)"
// RUN: %{check}

#include <cstdlib>
#include <cstring>

int main() {
  char *dst = (char *)malloc(15);
  char *guard = (char *)malloc(15); // keep adjacent memory mapped
  if (!dst || !guard) return 1;

  const char payload[32] = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";

  // CHECK: FLEXFAT ERROR: out-of-bounds error detected!
  OP;
  asm volatile("" : : "r"(dst), "r"(payload) : "memory");

  free(guard);
  free(dst);
  return 0;
}
