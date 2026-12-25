// RUN: %clangxx_flexfat -pthread -O0 %s -o %t && %run %t
// RUN: %clangxx_flexfat -pthread -O2 %s -o %t && %run %t

#include "../flexfat_test.h"
#include <thread>
#include <vector>

static void allocateRepeatedly(char id) {
  for (unsigned i = 0; i < 500; ++i) {
    char *p = allocate(23);
    memset(p, id, 23);
    p = (char *)realloc(p, 100);
    assert(p[0] == id && p[22] == id);
    free(p);
  }
}

int main() {
  std::vector<std::thread> threads;
  for (char id = 0; id < 4; ++id)
    threads.emplace_back(allocateRepeatedly, id);
  for (std::thread &thread : threads)
    thread.join();
}
