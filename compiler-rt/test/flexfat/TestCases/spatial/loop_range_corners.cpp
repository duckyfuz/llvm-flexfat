// Loops for which a range check before the loop is easy to get wrong. They must
// behave as with a check per access: the same runs report an error, and the
// report names an access that the loop makes and that is out of bounds.
//
// The -O1 builds compare the reported address and operation with the accesses
// listed below. Higher levels may merge accesses first.
//
// RUN: %clangxx_flexfat -O1 -DEXACT -fno-sanitize-flexfat-loop-range-checks %s -o %t.O1.off
// RUN: %clangxx_flexfat -O1 -DEXACT %s -o %t.O1.on
// RUN: %clangxx_flexfat -O3 -fno-vectorize -fno-sanitize-flexfat-loop-range-checks %s -o %t.O3.off
// RUN: %clangxx_flexfat -O3 -fno-vectorize %s -o %t.O3.on
// RUN: %clangxx_flexfat -O3 -fno-sanitize-flexfat-loop-range-checks %s -o %t.vec.off
// RUN: %clangxx_flexfat -O3 %s -o %t.vec.on
// The optimizer may assume that some of these loops end, and simplify them.
// RUN: %clangxx_flexfat -O1 -DEXACT -fno-finite-loops -fno-sanitize-flexfat-loop-range-checks %s -o %t.inf.off
// RUN: %clangxx_flexfat -O1 -DEXACT -fno-finite-loops %s -o %t.inf.on
// RUN: %run %t.O1.off > %t.O1.expected
// RUN: FileCheck %s --implicit-check-not=WRONG < %t.O1.expected
// RUN: %run %t.O1.on > %t.O1.actual
// RUN: diff %t.O1.expected %t.O1.actual
// RUN: %run %t.O3.off > %t.O3.expected
// RUN: %run %t.O3.on > %t.O3.actual
// RUN: diff %t.O3.expected %t.O3.actual
// RUN: %run %t.vec.off > %t.vec.expected
// RUN: %run %t.vec.on > %t.vec.actual
// RUN: diff %t.vec.expected %t.vec.actual
// RUN: %run %t.inf.off > %t.inf.expected
// RUN: FileCheck %s --check-prefix=INF --implicit-check-not=WRONG < %t.inf.expected
// RUN: %run %t.inf.on > %t.inf.actual
// RUN: diff %t.inf.expected %t.inf.actual

#include "../flexfat_test.h"

#include <limits.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

// The offset is separate because passing an out-of-bounds pointer is itself an
// error, which would hide the loop checks.
#define LOOP __attribute__((noinline)) static long

// Counters that can step over their bound.
LOOP ne_2(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 0; i != n; i += 2)
    p[i] ^= 1;
  return 0;
}
LOOP ne_2_int(char *base, long offset, long n) {
  char *p = base + offset;
  for (int i = 0; i != (int)n; i += 2)
    p[i] ^= 1;
  return 0;
}
LOOP ne_2_load(char *base, long offset, long n) {
  char *p = base + offset;
  long sum = 0;
  for (size_t i = 0; i != (size_t)n; i += 2)
    sum += p[i];
  return sum;
}
LOOP ne_3(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 0; i != n; i += 3)
    p[i] ^= 1;
  return 0;
}
LOOP ne_4_do(char *base, long offset, long n) {
  char *p = base + offset;
  unsigned i = 0;
  do {
    p[i] ^= 1;
    i += 4;
  } while (i != (unsigned)n);
  return 0;
}
LOOP ne_down_2_int(char *base, long offset, long n) {
  char *p = base + offset;
  for (int i = n; i != 0; i -= 2)
    p[i] ^= 1;
  return 0;
}
LOOP ne_down_3(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = n; i != 0; i -= 3)
    p[i] ^= 1;
  return 0;
}
LOOP ne_pairs(char *base, long offset, long n) {
  int *p = (int *)(base + offset);
  for (int i = 0; i != (int)n; i += 2) {
    p[i] ^= 1;
    p[i + 1] ^= 2;
  }
  return 0;
}
LOOP walk_2(char *base, long offset, long n) {
  char *p = base + offset;
  for (char *q = p, *end = p + n; q != end; q += 2)
    *q ^= 1;
  return 0;
}
LOOP walk_2_ints(char *base, long offset, long n) {
  int *p = (int *)(base + offset);
  for (int *q = p, *end = p + n; q != end; q += 2)
    *q ^= 1;
  return 0;
}
// The end is n bytes away, which may not be a whole number of elements.
LOOP walk_bytes(char *base, long offset, long n) {
  int *p = (int *)(base + offset);
  for (int *q = p, *end = (int *)(base + offset + n); q != end; ++q)
    *q ^= 1;
  return 0;
}
// The optimizer turns this into i != 0.
LOOP gt_down_4(char *base, long offset, long n) {
  char *p = base + offset;
  for (size_t i = n; i > 0; i -= 4)
    p[i] ^= 1;
  return 0;
}

// Bounds near the end of the counter's range, or in the other direction.
LOOP le_minus_1(char *base, long offset, long n) {
  char *p = base + offset;
  for (size_t i = 0; i <= (size_t)n - 1; i++)
    p[i] ^= 1;
  return 0;
}
LOOP le_minus_4(char *base, long offset, long n) {
  char *p = base + offset;
  for (size_t i = 0; i <= (size_t)n - 4; i += 4)
    p[i] ^= 1;
  return 0;
}
LOOP le_minus_1_unsigned(char *base, long offset, long n) {
  char *p = base + offset;
  for (unsigned i = 0; i <= (unsigned)n - 1; i++)
    p[i] ^= 1;
  return 0;
}
LOOP le_int(char *base, long offset, long n) {
  char *p = base + offset;
  for (int i = 0; i <= (int)n; i++)
    p[i] ^= 1;
  return 0;
}
// Counts down from n % 256 to n / 256.
LOOP ge_down(char *base, long offset, long n) {
  char *p = base + offset;
  for (size_t i = n % 256, last = n / 256; i >= last; i--)
    p[i] ^= 1;
  return 0;
}
LOOP ge_down_2(char *base, long offset, long n) {
  char *p = base + offset;
  for (size_t i = n % 256, last = n / 256; i >= last; i -= 2)
    p[i] ^= 1;
  return 0;
}
LOOP lt_away(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 9; i < n; i--)
    p[i] ^= 1;
  return 0;
}
LOOP ge_down_shorts(char *base, long offset, long n) {
  short *p = (short *)(base + offset);
  long sum = 0;
  for (unsigned i = 9; i >= (unsigned)n; i--)
    sum += p[i];
  return sum;
}
// A narrow counter wraps around after a few accesses.
LOOP le_byte(char *base, long offset, long n) {
  char *p = base + offset;
  unsigned char i = 250;
  do
    p[i - 250] ^= 1;
  while (++i <= (unsigned char)n);
  return 0;
}
LOOP lt_byte_2(char *base, long offset, long n) {
  char *p = base + offset;
  for (unsigned char i = 250; i < (unsigned char)n; i += 2)
    p[i - 250] ^= 1;
  return 0;
}

// The address of the last access can wrap around to the object.
LOOP longs_up(char *base, long offset, long n) {
  long *p = (long *)(base + offset);
  for (size_t i = 0; i < (size_t)n; i++)
    p[i] ^= 1;
  return 0;
}
LOOP longs_down(char *base, long offset, long n) {
  long *p = (long *)(base + offset);
  for (size_t i = 0; i < (size_t)n; i++)
    *p-- ^= 1;
  return 0;
}

// The first and the last access are of different kinds.
LOOP load_store(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 0; i < n; i++)
    p[2 * i + 1] = p[2 * i] ^ 1;
  return 0;
}
LOOP store_load(char *base, long offset, long n) {
  char *p = base + offset;
  long sum = 0;
  for (long i = 0; i < n; i++) {
    p[2 * i] = i;
    sum += p[2 * i + 1];
  }
  return sum;
}
LOOP load_store_down(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = n - 1; i >= 0; i--)
    p[2 * i + 1] = p[2 * i] ^ 1;
  return 0;
}
LOOP store_load_down(char *base, long offset, long n) {
  char *p = base + offset;
  long sum = 0;
  for (long i = n - 1; i >= 0; i--) {
    p[2 * i] = i;
    sum += p[2 * i + 1];
  }
  return sum;
}

// Memory that FlexFat does not manage. Offsets and counts are in longs.
LOOP foreign(char *base, long offset, long n) {
  long *p = (long *)base;
  long sum = 0;
  for (long i = offset; i < n; i++)
    sum += p[i];
  return sum;
}
LOOP foreign_unsigned(char *base, long offset, long n) {
  long *p = (long *)base + offset;
  long sum = 0;
  for (size_t i = 0; i < (size_t)n; i++)
    sum += p[i];
  return sum;
}
// Too large for a POW2 slot. The long before the block holds its size. Custom
// layouts may have a slot for it, which leaves nothing to test.
LOOP foreign_malloc(char *, long offset, long n) {
  long *p = (long *)malloc(opaque(3UL << 29));
  if (!p || isManaged(p))
    return 0;
  opaque(p); // Keeps the loads from uninitialized memory.
  long sum = 0;
  for (long i = offset; i < n; i++)
    sum += p[i];
  return sum;
}

// An access of each iteration, relative to that iteration's address.
struct Access {
  long offset;
  long width;
  const char *operations; // "r", "w" or both.
};
struct Run {
  long offset;
  long n;
};
const int SegfaultStatus = 42;

enum Memory { Object, Mapping, Null };

struct {
  const char *name;
  long (*run)(char *, long, long);
  std::vector<Run> runs;
  long stride = 0;
  std::vector<Access> accesses;
  long (*first)(long) = [](long) { return 0L; }; // Offset of iteration 0.
  Memory memory = Object;
} loops[] = {
    // A 63-byte object ends at the reserved byte of its slot.
    {"ne_2", ne_2, {{0, 8}, {0, 64}, {0, 66}, {0, 7}, {0, 61}}, 2,
     {{0, 1, "rw"}}},
    {"ne_2_int", ne_2_int, {{0, 8}, {0, 64}, {0, 66}, {0, 7}, {0, 61}}, 2,
     {{0, 1, "rw"}}},
    {"ne_2_load", ne_2_load, {{0, 8}, {0, 64}, {0, 66}, {0, 7}, {0, 61}}, 2,
     {{0, 1, "r"}}},
    {"ne_3", ne_3, {{0, 9}, {0, 63}, {0, 66}, {0, 7}, {0, 62}}, 3,
     {{0, 1, "rw"}}},
    {"ne_4_do", ne_4_do, {{0, 8}, {0, 64}, {0, 68}, {0, 6}, {0, 63}}, 4,
     {{0, 1, "rw"}}},
    {"ne_down_2_int", ne_down_2_int, {{0, 8}, {0, 62}, {0, 64}, {0, 7}}, -2,
     {{0, 1, "rw"}}, [](long n) { return n; }},
    {"ne_down_3", ne_down_3, {{0, 9}, {0, 60}, {0, 63}, {0, 7}}, -3,
     {{0, 1, "rw"}}, [](long n) { return n; }},
    {"ne_pairs", ne_pairs, {{0, 4}, {0, 14}, {0, 18}, {0, 5}, {0, 15}}, 8,
     {{0, 4, "rw"}, {4, 4, "rw"}}},
    {"walk_2", walk_2, {{0, 8}, {0, 64}, {0, 7}, {0, 61}}, 2, {{0, 1, "rw"}}},
    {"walk_2_ints", walk_2_ints, {{0, 4}, {0, 16}, {0, 5}, {0, 15}}, 8,
     {{0, 4, "rw"}}},
    {"walk_bytes", walk_bytes, {{0, 16}, {0, 64}, {0, 68}, {0, 18}, {0, 63}}, 4,
     {{0, 4, "rw"}}},
    {"gt_down_4", gt_down_4, {{0, 8}, {0, 60}, {0, 64}, {0, 7}}, -4,
     {{0, 1, "rw"}}, [](long n) { return n; }},
    {"le_minus_1", le_minus_1, {{0, 5}, {0, 63}, {0, 64}}, 1,
     {{0, 1, "rw"}}},
    {"le_minus_4", le_minus_4, {{0, 8}, {0, 63}, {0, 68}, {0, 3}}, 4,
     {{0, 1, "rw"}}},
    {"le_minus_1_unsigned", le_minus_1_unsigned,
     {{0, 5}, {0, 63}, {0, 64}}, 1, {{0, 1, "rw"}}},
    {"le_int", le_int, {{0, 5}, {0, 62}, {0, 63}, {0, INT_MAX}}, 1,
     {{0, 1, "rw"}}},
    {"ge_down", ge_down, {{0, 256 + 5}, {0, 256 + 63}, {0, 5}}, -1,
     {{0, 1, "rw"}}, [](long n) { return n % 256; }},
    {"ge_down_2", ge_down_2, {{0, 512 + 8}, {0, 512 + 64}, {0, 8}}, -2,
     {{0, 1, "rw"}}, [](long n) { return n % 256; }},
    {"lt_away", lt_away, {{0, 5}, {0, 9}, {0, 10}, {0, 20}}, -1,
     {{0, 1, "rw"}}, [](long) { return 9L; }},
    {"ge_down_shorts", ge_down_shorts, {{0, 5}, {44, 5}, {46, 5}, {0, 0}}, -2,
     {{0, 2, "r"}}, [](long) { return 18L; }},
    {"le_byte", le_byte, {{0, 253}, {58, 254}, {59, 254}, {0, 255}}, 1,
     {{0, 1, "rw"}}},
    {"lt_byte_2", lt_byte_2, {{0, 253}, {58, 254}, {59, 254}, {0, 255}}, 2,
     {{0, 1, "rw"}}},

    {"longs_up", longs_up,
     {{0, 7}, {0, 9}, {0, 1L << 45}, {0, 1L << 60}, {0, (1L << 61) + 1},
      {0, (1L << 61) + 3}, {8, 1L << 61}, {0, -1}}, 8, {{0, 8, "rw"}}},
    {"longs_down", longs_down,
     {{0, 1}, {48, 7}, {0, 2}, {0, 1L << 45}, {0, 1L << 60},
      {0, (1L << 61) + 1}, {8, (1L << 61) + 2}, {8, 1L << 61}, {0, -1}}, -8,
     {{0, 8, "rw"}}},

    {"load_store", load_store, {{0, 31}, {0, 32}, {1, 31}, {-1, 5}, {-2, 5}},
     2, {{0, 1, "r"}, {1, 1, "w"}}},
    {"store_load", store_load, {{0, 31}, {0, 32}, {1, 31}, {-1, 5}, {-2, 5}},
     2, {{0, 1, "w"}, {1, 1, "r"}}},
    {"load_store_down", load_store_down,
     {{0, 31}, {0, 32}, {1, 31}, {-1, 5}, {-2, 5}}, -2,
     {{0, 1, "r"}, {1, 1, "w"}}, [](long n) { return 2 * n - 2; }},
    {"store_load_down", store_load_down,
     {{0, 31}, {0, 32}, {1, 31}, {-1, 5}, {-2, 5}}, -2,
     {{0, 1, "w"}, {1, 1, "r"}}, [](long n) { return 2 * n - 2; }},

    // The mapping has 8192 longs on either side of its middle, and
    // inaccessible memory beyond them.
    {"mapping", foreign,
     {{0, 8192}, {-8192, 8192}, {-1, 5}, {0, 8193}, {-8193, 5}, {0, LONG_MAX}},
     0, {}, nullptr, Mapping},
    {"mapping_unsigned", foreign_unsigned,
     {{0, 8192}, {-8192, 16384}, {0, 8193}, {0, 1L << 60},
      {0, (1L << 61) + 1}, {-1, -1}}, 0, {}, nullptr, Mapping},
    {"null", foreign, {{0, 5}, {-1, 5}, {-2, 5}, {-2, 0}, {0, LONG_MAX}}, 0, {},
     nullptr, Null},
    {"null_unsigned", foreign_unsigned,
     {{0, 5}, {-2, 5}, {0, (1L << 61) + 1}, {-2, -1}}, 0, {}, nullptr, Null},
    {"foreign_malloc", foreign_malloc, {{0, 100}, {-1, 100}, {-1, 0}}},
};

static char *map() {
  long half = 8192 * sizeof(long), guard = 1 << 16;
  char *p = (char *)mmap(nullptr, 2 * guard + 2 * half, PROT_NONE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  assert(p != MAP_FAILED);
  if (mprotect(p + guard, 2 * half, PROT_READ | PROT_WRITE))
    abort();
  return p + guard + half;
}

int main() {
  // The neighbours absorb overflows that are missed.
  char *p[3];
  for (char *&q : p) {
    q = (char *)calloc(1, 63);
    assert(q);
  }
  char *mapping = map();
  const long slot = untag(p[1]) - __flexfat_get_offset(address(p[1]));
  const long bound = slotSize(p[1]) - 1;

  for (auto &loop : loops)
    for (Run run : loop.runs) {
      fflush(stdout);
      int fds[2];
      if (pipe(fds))
        abort();
      pid_t child = fork();
      if (!child) {
        dup2(fds[1], 2);
        close(fds[0]);
        close(fds[1]);
        // Exit at once: a core dump of the allocator's regions takes seconds.
        signal(SIGSEGV, [](int) { _exit(SegfaultStatus); });
        signal(SIGBUS, [](int) { _exit(SegfaultStatus); });
        // A missed error can leave a loop that never ends.
        alarm(20);
        char *object = p[1] - __flexfat_get_offset(address(p[1]));
        char *base = loop.memory == Object    ? object
                     : loop.memory == Mapping ? mapping
                                              : nullptr;
        opaque(loop.run(opaque(base), run.offset, run.n));
        _exit(0);
      }
      close(fds[1]);
      std::vector<char> text;
      char buffer[4096];
      for (ssize_t n; (n = read(fds[0], buffer, sizeof(buffer))) > 0;)
        text.insert(text.end(), buffer, buffer + n);
      text.push_back(0);
      close(fds[0]);
      int status = 0;
      waitpid(child, &status, 0);

      const char *report = strstr(text.data(), "out-of-bounds error");
      printf("%s offset=%ld n=%ld %s", loop.name, run.offset, run.n,
             report                                    ? "error"
             : status == W_EXITCODE(SegfaultStatus, 0) ? "segfault"
             : status                                  ? "failure"
                                                       : "ok");
#ifdef EXACT
      const char *operation = report ? strstr(report, "operation = ") : nullptr;
      const char *pointer = report ? strstr(report, "pointer   = ") : nullptr;
      if (operation && pointer && loop.memory == Object && loop.stride) {
        char kind = operation[strlen("operation = ")];
        long blamed =
            strtol(pointer + strlen("pointer   = "), nullptr, 16) << 8 >> 8;
        bool made = false, matches = false;
        for (const Access &access : loop.accesses) {
          // Addresses wrap around, so this is modulo 2^64.
          unsigned long distance = blamed - access.offset - slot - run.offset -
                                   loop.first(run.n);
          if (loop.stride < 0)
            distance = -distance;
          if (distance % labs(loop.stride))
            continue;
          made = true;
          matches |= strchr(access.operations, kind) != nullptr;
        }
        if (!made || (blamed >= slot && blamed < slot + bound))
          printf(" WRONG ADDRESS");
        else if (!matches)
          printf(" WRONG OPERATION");
      }
#endif
      printf("\n");
    }
}

// CHECK: ne_2 offset=0 n=64 ok
// CHECK: ne_2 offset=0 n=7 error
// CHECK: ne_down_3 offset=0 n=60 ok
// CHECK: ne_down_3 offset=0 n=7 error
// CHECK: walk_2 offset=0 n=7 error
// CHECK: le_minus_1 offset=0 n=63 ok
// CHECK: le_minus_4 offset=0 n=3 error
// CHECK: ge_down offset=0 n=5 error
// CHECK: lt_away offset=0 n=20 error
// CHECK: longs_up offset=0 n=2305843009213693953 error
// CHECK: longs_down offset=0 n=2305843009213693953 error
// CHECK: load_store offset=0 n=31 ok
// CHECK: load_store offset=0 n=32 error
// CHECK: mapping offset=-8192 n=8192 ok
// CHECK: mapping offset=0 n=9223372036854775807 segfault
// CHECK: null offset=0 n=5 segfault
// CHECK: foreign_malloc offset=-1 n=100 ok

// INF: walk_bytes offset=0 n=64 ok
// INF: walk_bytes offset=0 n=18 error
// INF: gt_down_4 offset=0 n=60 ok
// INF: gt_down_4 offset=0 n=7 error
// INF: ge_down_shorts offset=0 n=5 ok
// INF: ge_down_shorts offset=0 n=0 error
// INF: le_byte offset=0 n=253 ok
// INF: le_byte offset=0 n=255 error
// INF: lt_byte_2 offset=0 n=253 ok
// INF: lt_byte_2 offset=0 n=255 error
