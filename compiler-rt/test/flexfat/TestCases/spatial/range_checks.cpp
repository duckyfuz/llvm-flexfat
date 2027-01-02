// One check for several accesses, in a loop or in one block, must report an
// error exactly when a check for each access would have. The report must name
// an access that is made, and that is itself out of bounds.
//
// At -O1 the results must match the accesses listed in the table below. At -O3,
// accesses may be merged first, which changes the one to report. The start of a
// merged access can also be in bounds when that of a part is not, so without
// whole-access checks the results are compared with those of separate checks.
//
// RUN: %clangxx_flexfat -O1 %s -o %t
// RUN: %run %t exact
// RUN: %clangxx_flexfat -O1 -fsanitize-flexfat-check-whole-access %s -o %t
// RUN: %run %t exact whole
// RUN: %clangxx_flexfat -O3 -fsanitize-flexfat-check-whole-access %s -o %t
// RUN: %run %t whole
// RUN: %clangxx_flexfat -O3 -fno-sanitize-flexfat-range-checks %s -o %t
// RUN: %run %t > %t.expected
// RUN: %clangxx_flexfat -O3 %s -o %t
// RUN: %run %t | diff %t.expected -

#include "../flexfat_test.h"

#include <limits.h>
#include <sys/mman.h>

// The offset is separate because passing an out-of-bounds pointer is itself an
// error, which would hide the checks of the accesses. All objects hold zeros,
// except that other[3] is 1.
#define FUNCTION(NAME)                                                         \
  __attribute__((noinline)) static long NAME(char *base, char *other,          \
                                             long offset, long n)

// A loop over bytes, with the given head.
#define BYTES(NAME, ...)                                                       \
  FUNCTION(NAME) {                                                             \
    char *p = base + offset;                                                   \
    for (__VA_ARGS__)                                                          \
      p[i] ^= 1;                                                               \
    return 0;                                                                  \
  }

BYTES(up, int i = 0; i < (int)n; i++)
// Counters that can step over their bound.
BYTES(ne_2, long i = 0; i != n; i += 2)
BYTES(ne_2_int, int i = 0; i != (int)n; i += 2)
BYTES(ne_3, long i = 0; i != n; i += 3)
BYTES(ne_down_2_int, int i = n; i != 0; i -= 2)
BYTES(ne_down_3, long i = n; i != 0; i -= 3)
BYTES(gt_down_4, size_t i = n; i > 0; i -= 4) // Optimized to i != 0.
// Bounds near the end of the counter's range, or in the other direction.
BYTES(le_minus_1, size_t i = 0; i <= (size_t)n - 1; i++)
BYTES(le_minus_1_unsigned, unsigned i = 0; i <= (unsigned)n - 1; i++)
BYTES(le_minus_4, size_t i = 0; i <= (size_t)n - 4; i += 4)
BYTES(le_int, int i = 0; i <= (int)n; i++)
BYTES(ge_down, size_t i = n % 256, last = n / 256; i >= last; i--)
BYTES(ge_down_2, size_t i = n % 256, last = n / 256; i >= last; i -= 2)
BYTES(lt_away, long i = 9; i < n; i--)

FUNCTION(ne_4_do) {
  char *p = base + offset;
  unsigned i = 0;
  do {
    p[i] ^= 1;
    i += 4;
  } while (i != (unsigned)n);
  return 0;
}
FUNCTION(ne_pairs) {
  int *p = (int *)(base + offset);
  for (int i = 0; i != (int)n; i += 2) {
    p[i] ^= 1;
    p[i + 1] ^= 2;
  }
  return 0;
}
FUNCTION(walk_2) {
  char *p = base + offset;
  for (char *q = p, *end = p + n; q != end; q += 2)
    *q ^= 1;
  return 0;
}
// The end is n bytes away, which may not be a whole number of elements.
FUNCTION(walk_bytes) {
  int *p = (int *)(base + offset);
  for (int *q = p, *end = (int *)(base + offset + n); q != end; ++q)
    *q ^= 1;
  return 0;
}
FUNCTION(ge_down_shorts) {
  short *p = (short *)(base + offset);
  long sum = 0;
  for (unsigned i = 9; i >= (unsigned)n; i--)
    sum += p[i];
  return sum;
}
// A narrow counter wraps around after a few accesses.
FUNCTION(le_byte) {
  char *p = base + offset;
  unsigned char i = 250;
  do
    p[i - 250] ^= 1;
  while (++i <= (unsigned char)n);
  return 0;
}
FUNCTION(lt_byte_2) {
  char *p = base + offset;
  for (unsigned char i = 250; i < (unsigned char)n; i += 2)
    p[i - 250] ^= 1;
  return 0;
}

// The address of the last access can wrap around to the object.
FUNCTION(longs_up) {
  long *p = (long *)(base + offset);
  for (size_t i = 0; i < (size_t)n; i++)
    p[i] ^= 1;
  return 0;
}
FUNCTION(longs_down) {
  long *p = (long *)(base + offset);
  for (size_t i = 0; i < (size_t)n; i++)
    *p-- ^= 1;
  return 0;
}
FUNCTION(longs_sum) {
  long *p = (long *)(base + offset);
  long sum = 0;
  for (long i = 0; i < n; i++)
    sum += p[i];
  return sum;
}
// Too large for a POW2 slot. The long before the block holds its size. Custom
// layouts may have a slot for it, which leaves nothing to test.
FUNCTION(large_malloc) {
  char *p = (char *)malloc(opaque(3UL << 29));
  if (!p || isManaged(p))
    return 0;
  opaque(p); // Keeps the loads from uninitialized memory.
  long sum = 0;
  for (long i = 0; i < n; i++)
    sum += ((long *)(p + offset))[i];
  return sum;
}

// The accesses of an iteration differ.
FUNCTION(load_store) {
  char *p = base + offset;
  for (long i = 0; i < n; i++)
    p[2 * i + 1] = p[2 * i] ^ 1;
  return 0;
}
FUNCTION(load_store_down) {
  char *p = base + offset;
  for (long i = n - 1; i >= 0; i--)
    p[2 * i + 1] = p[2 * i] ^ 1;
  return 0;
}
FUNCTION(store_load) {
  char *p = base + offset;
  long sum = 0;
  for (long i = 0; i < n; i++) {
    p[2 * i] = i;
    sum += p[2 * i + 1];
  }
  return sum;
}
// The accesses start at the same address, but one is twice as fast.
FUNCTION(two_strides) {
  char *p = base + offset;
  long sum = 0;
  for (long i = 0; i < n; i++) {
    sum += p[i];
    p[2 * i] ^= 1;
  }
  return sum;
}
FUNCTION(stencil) {
  char *p = base + offset;
  for (long i = 1; i < n - 1; i++)
    p[i] = p[i - 1] + p[i] + p[i + 1];
  return 0;
}
// The store starts after the load of its iteration, but ends before it.
FUNCTION(mixed_up) {
  char *p = base + offset;
  for (long i = 0; i < n; i++)
    p[8 * i + 4] = ((long *)p)[i] + 1;
  return 0;
}
FUNCTION(mixed_down) {
  char *p = base + offset;
  for (long i = n - 1; i >= 0; i--)
    p[8 * i + 4] = ((long *)p)[i] + 1;
  return 0;
}
FUNCTION(conditional_loop) {
  char *p = base + offset;
  for (long i = 0; i < n; i++)
    if (i % 5 == 2)
      p[i] += 1;
  return 0;
}
FUNCTION(nested) {
  char *p = base + offset;
  for (long row = 0; row < n; row++)
    for (long i = 0; i < 8; i++)
      p[row * 8 + i] += 1;
  return 0;
}

// The address of an annotated field is the result of a call, so its slot is
// recovered from that address. Other fields keep the slot of the base.
struct __attribute__((packed)) Fields {
  int low;
  int annotated __attribute__((annotate("")));
  int high;
};
FUNCTION(annotated_loop) {
  int *p = &((Fields *)(base + offset))->annotated;
  long sum = 0;
  for (long i = 0; i < n; i++)
    sum = sum * 3 + p[i];
  return sum;
}
FUNCTION(annotated_first) {
  Fields *p = (Fields *)(base + offset);
  long sum = p->annotated;
  return sum + 3 * p->low + 5 * p->high;
}
FUNCTION(annotated_second) {
  Fields *p = (Fields *)(base + offset);
  long sum = p->low;
  return sum + 3 * p->annotated + 5 * p->high;
}

template <typename T> static inline T load(const char *p) {
  T value;
  __builtin_memcpy(&value, p, sizeof(T));
  return value;
}
template <typename T> static inline void store(char *p, T value) {
  __builtin_memcpy(p, &value, sizeof(T));
}

// Groups of accesses in one block.
FUNCTION(forward) {
  char *p = base + offset;
  return p[0] + 3 * p[1] + 5 * p[2];
}
FUNCTION(out_of_order) {
  char *p = base + offset;
  return p[0] + 3 * p[3] + 5 * p[-3] + 7 * p[1];
}
FUNCTION(two_updates) {
  char *p = base + offset;
  p[0] += 1;
  p[5] ^= 3;
  return 0;
}
FUNCTION(wide_first) {
  char *p = base + offset;
  long wide = load<long>(p);
  p[4] = 1;
  return wide;
}
FUNCTION(wide_last) {
  char *p = base + offset;
  char narrow = p[0];
  store<long>(p + 4, 1);
  return narrow;
}
// The access that ends last is neither the first nor the last to start.
FUNCTION(wide_middle) {
  char *p = base + offset;
  int low = load<int>(p - 4);
  store<long>(p, 1);
  store<short>(p + 5, 2);
  return low;
}
FUNCTION(pointer_walk) {
  char *p = base + offset;
  long sum = *p++;
  sum += 3 * *p++;
  sum += 5 * *p++;
  sum += 7 * *p++;
  return sum;
}
FUNCTION(interleaved) {
  char *p = base + offset;
  char *q = other + offset;
  long sum = p[1] + 3 * q[2];
  return sum + 5 * p[2] + 7 * q[0];
}
// The selected pointer is the largest of three, so the next address is known
// relative to the base too. The slot of the former is that of its address.
FUNCTION(after_largest) {
  char *p = base;
  unsigned long x = opaque(1L), y = opaque(2L), z = offset;
  char *px = p + x, *py = p + y, *pz = p + z;
  unsigned long largest = x > y ? x : y;
  char *q = x > y ? px : py;
  if (z > largest) {
    largest = z;
    q = pz;
  }
  q[0] = 1;
  p[largest + 1] = 2;
  return px[-opaque(1L)] + py[-opaque(2L)] + pz[-opaque(offset)];
}
int table[256];
FUNCTION(table_lookup) {
  char *ref = base + offset;
  char *org = other + offset;
  int *t = table + 128;
  long sum = 0;
#define TERM sum += t[*ref++ - *org++];
#define TERMS TERM TERM TERM TERM
  TERMS TERMS TERMS TERMS
  return sum;
}
// Leaves the loop during the fourth iteration.
FUNCTION(loop_break) {
  char *p = base + offset;
  long sum = 0;
  for (long i = 0; i < 9; i++) {
    sum += p[i] + 3 * p[i + 1];
    if (other[i])
      break;
    sum += 5 * p[i + 3] + 7 * p[i + 4];
  }
  return sum;
}
FUNCTION(loop_walk) {
  char *p = base + offset;
  long sum = 0;
  do {
    sum += *p++;
    sum += 3 * *p++;
  } while (!*other++);
  return sum;
}
// The second access is not reached.
FUNCTION(conditional) {
  char *p = base + offset;
  long sum = p[0];
  if (other[0])
    sum += p[1];
  return sum;
}
__attribute__((noinline)) static void leave(int how) {
  if (opaque(how) == 1)
    _exit(0);
  if (opaque(how) == 2)
    throw 1;
}
template <int How> FUNCTION(call) {
  char *p = base + offset;
  long sum = p[0] + 3 * p[1];
  leave(How);
  return sum + 5 * p[2] + 7 * p[3];
}
// The index wraps around to zero, 4 GiB below the first access.
FUNCTION(wrapping_index) {
  char *p = base + offset - 0xffffffffL;
  unsigned i = other[3] - 2u;
  return p[i] + 3 * p[i + 1];
}
FUNCTION(far_apart) {
  char *p = base + offset;
  return p[0] + 3 * p[1L << 40];
}
FUNCTION(stack) {
  char local[8];
  opaque(&local[0]);
  local[0] = offset;
  local[1] = 1;
  local[7] = 2;
  opaque(&local[0]);
  return local[0] + local[7];
}

// An access of each iteration, relative to that iteration's address.
struct Access {
  long start;
  const char *operations = "r"; // "r", "w" or both.
  long width = 1;
  long count = 1; // That many, next to each other.
  bool other = false;
  bool annotated = false;
};
const unsigned long Endless = ULONG_MAX;
struct Run {
  long offset;
  long n;
  unsigned long iterations; // Unless it stops with an error.
  long first = 0;           // Distance of the first iteration from the offset.
};
enum Memory { Object, Mapping, Null, Unlimited };
const long MappingSize = 1 << 17; // The base is in the middle.

struct Case {
  const char *name;
  long (*function)(char *, char *, long, long);
  std::initializer_list<Access> accesses; // Those that are reached.
  long stride = 0;
  // By default, one iteration at each offset near the ends of the slot.
  std::initializer_list<Run> runs = {};
  Memory memory = Object;
} cases[] = {
    // A 63-byte object ends at the reserved byte of its slot.
    {"up", up, {{0, "rw"}}, 1,
     {{0, 63, 63}, {0, 64, 64}, {16, 47, 47}, {16, 48, 48}, {-1, 1, 1},
      {-1, 0, 0}, {-1, -1, 0}}},
    {"ne_2", ne_2, {{0, "rw"}}, 2,
     {{0, 8, 4}, {0, 64, 32}, {0, 66, 33}, {0, 7, Endless}, {0, 61, Endless}}},
    {"ne_2_int", ne_2_int, {{0, "rw"}}, 2,
     {{0, 8, 4}, {0, 64, 32}, {0, 66, 33}, {0, 7, Endless}, {0, 61, Endless}}},
    {"ne_3", ne_3, {{0, "rw"}}, 3,
     {{0, 9, 3}, {0, 63, 21}, {0, 66, 22}, {0, 7, Endless}, {0, 62, Endless}}},
    {"ne_4_do", ne_4_do, {{0, "rw"}}, 4,
     {{0, 8, 2}, {0, 64, 16}, {0, 68, 17}, {0, 6, Endless}, {0, 63, Endless}}},
    {"ne_down_2_int", ne_down_2_int, {{0, "rw"}}, -2,
     {{0, 8, 4, 8}, {0, 62, 31, 62}, {0, 64, 32, 64}, {0, 7, Endless, 7}}},
    {"ne_down_3", ne_down_3, {{0, "rw"}}, -3,
     {{0, 9, 3, 9}, {0, 60, 20, 60}, {0, 63, 21, 63}, {0, 7, Endless, 7}}},
    {"ne_pairs", ne_pairs, {{0, "rw", 4, 2}}, 8,
     {{0, 4, 2}, {0, 14, 7}, {0, 18, 9}, {0, 5, Endless}, {0, 15, Endless}}},
    {"walk_2", walk_2, {{0, "rw"}}, 2,
     {{0, 8, 4}, {0, 64, 32}, {0, 7, Endless}, {0, 61, Endless}}},
    {"walk_bytes", walk_bytes, {{0, "rw", 4}}, 4,
     {{0, 16, 4}, {0, 64, 16}, {0, 68, 17}, {0, 18, Endless},
      {0, 63, Endless}}},
    {"gt_down_4", gt_down_4, {{0, "rw"}}, -4,
     {{0, 8, 2, 8}, {0, 60, 15, 60}, {0, 64, 16, 64}, {0, 7, Endless, 7}}},
    {"le_minus_1", le_minus_1, {{0, "rw"}}, 1,
     {{0, 5, 5}, {0, 63, 63}, {0, 64, 64}}},
    {"le_minus_1_unsigned", le_minus_1_unsigned, {{0, "rw"}}, 1,
     {{0, 5, 5}, {0, 63, 63}, {0, 64, 64}}},
    {"le_minus_4", le_minus_4, {{0, "rw"}}, 4,
     {{0, 8, 2}, {0, 63, 15}, {0, 68, 17}, {0, 3, Endless}}},
    {"le_int", le_int, {{0, "rw"}}, 1,
     {{0, 5, 6}, {0, 62, 63}, {0, 63, 64}, {0, INT_MAX, Endless}}},
    // These count down from n % 256 to n / 256.
    {"ge_down", ge_down, {{0, "rw"}}, -1,
     {{0, 256 + 5, 5, 5}, {0, 256 + 63, 63, 63}, {0, 5, Endless, 5}}},
    {"ge_down_2", ge_down_2, {{0, "rw"}}, -2,
     {{0, 512 + 8, 4, 8}, {0, 512 + 64, 32, 64}, {0, 8, Endless, 8}}},
    {"lt_away", lt_away, {{0, "rw"}}, -1,
     {{0, 5, 0, 9}, {0, 9, 0, 9}, {0, 10, Endless, 9}, {0, 20, Endless, 9}}},
    {"ge_down_shorts", ge_down_shorts, {{0, "r", 2}}, -2,
     {{0, 5, 5, 18}, {44, 5, 5, 18}, {46, 5, 5, 18}, {0, 0, Endless, 18}}},
    {"le_byte", le_byte, {{0, "rw"}}, 1,
     {{0, 253, 4}, {58, 254, 5}, {59, 254, 5}, {0, 255, Endless}}},
    {"lt_byte_2", lt_byte_2, {{0, "rw"}}, 2,
     {{0, 253, 2}, {60, 254, 2}, {61, 254, 2}, {0, 255, Endless}}},

    {"longs_up", longs_up, {{0, "rw", 8}}, 8,
     {{0, 7, 7}, {0, 8, 8}, {0, 9, 9}, {0, 1L << 45, 1UL << 45},
      {0, 1L << 60, 1UL << 60}, {0, (1L << 61) + 1, (1UL << 61) + 1},
      {0, (1L << 61) + 3, (1UL << 61) + 3}, {8, 1L << 61, 1UL << 61},
      {0, -1, Endless}}},
    {"longs_down", longs_down, {{0, "rw", 8}}, -8,
     {{0, 1, 1}, {48, 7, 7}, {0, 2, 2}, {0, 1L << 45, 1UL << 45},
      {0, 1L << 60, 1UL << 60}, {0, (1L << 61) + 1, (1UL << 61) + 1},
      {8, (1L << 61) + 2, (1UL << 61) + 2}, {8, 1L << 61, 1UL << 61},
      {0, -1, Endless}}},
    {"mapping", longs_sum, {{0, "r", 8}}, 8,
     {{0, 8192, 8192}, {-65536, 16384, 16384}, {-8, 6, 6}, {0, 8193, 8193},
      {-65544, 5, 5}, {0, LONG_MAX, LONG_MAX}}, Mapping},
    {"mapping_unsigned", longs_up, {{0, "rw", 8}}, 8,
     {{0, 8192, 8192}, {-65536, 16384, 16384}, {0, 8193, 8193},
      {0, 1L << 60, 1UL << 60}, {0, (1L << 61) + 1, (1UL << 61) + 1},
      {-8, -1, Endless}}, Mapping},
    {"null", longs_sum, {{0, "r", 8}}, 8,
     {{0, 5, 5}, {-8, 6, 6}, {-16, 2, 2}, {0, LONG_MAX, LONG_MAX}}, Null},
    {"null_unsigned", longs_up, {{0, "rw", 8}}, 8,
     {{0, 5, 5}, {-16, 5, 5}, {0, (1L << 61) + 1, (1UL << 61) + 1},
      {-16, -1, Endless}}, Null},
    {"large_malloc", large_malloc, {{0, "r", 8}}, 8,
     {{0, 100, 100}, {-8, 101, 101}, {-8, 1, 1}}, Unlimited},

    {"load_store", load_store, {{0, "r"}, {1, "w"}}, 2,
     {{0, 31, 31}, {0, 32, 32}, {1, 31, 31}, {-1, 5, 5}, {-2, 5, 5}}},
    {"load_store_down", load_store_down, {{0, "r"}, {1, "w"}}, -2,
     {{0, 31, 31, 60}, {0, 32, 32, 62}, {1, 31, 31, 60}, {-1, 5, 5, 8},
      {-2, 5, 5, 8}}},
    {"store_load", store_load, {{0, "w"}, {1, "r"}}, 2,
     {{0, 31, 31}, {0, 32, 32}, {1, 31, 31}, {-1, 5, 5}, {-2, 5, 5}}},
    // The slower access stays in bounds here.
    {"two_strides", two_strides, {{0, "rw"}}, 2,
     {{0, 32, 32}, {0, 33, 33}, {0, 63, 63}}},
    {"stencil", stencil, {{-1, "r"}, {0, "rw"}, {1, "r"}}, 1,
     {{0, 63, 61, 1}, {0, 64, 62, 1}, {-1, 5, 3, 1}, {-1, 2, 0, 1}}},
    {"mixed_up", mixed_up, {{0, "r", 8}, {4, "w"}}, 8,
     {{0, 7, 7}, {0, 8, 8}, {0, 9, 9}, {-8, 3, 3}}},
    {"mixed_down", mixed_down, {{0, "r", 8}, {4, "w"}}, -8,
     {{0, 7, 7, 48}, {0, 8, 8, 56}, {0, 9, 9, 64}, {-8, 3, 3, 16}}},
    {"conditional_loop", conditional_loop, {{0, "rw"}}, 5,
     {{0, 67, 13, 2}, {0, 68, 14, 2}, {-2, 5, 1, 2}, {-3, 5, 1, 2},
      {-3, 2, 0, 2}}},
    {"nested", nested, {{0, "rw", 1, 8}}, 8,
     {{0, 7, 7}, {0, 8, 8}, {-1, 1, 1}, {-1, 0, 0}}},
    {"annotated_loop", annotated_loop, {{4, "r", 4, 1, false, true}}, 4,
     {{0, 14, 14}, {0, 15, 15}, {0, 16, 16}, {-4, 15, 15}, {-8, 1, 1},
      {-8, 2, 2}, {60, 15, 15}, {60, 17, 17}}},

    {"annotated_first", annotated_first,
     {{4, "r", 4, 1, false, true}, {0, "r", 4}, {8, "r", 4}}},
    {"annotated_second", annotated_second,
     {{0, "r", 4}, {4, "r", 4, 1, false, true}, {8, "r", 4}}},
    {"forward", forward, {{0, "r", 1, 3}}},
    {"out_of_order", out_of_order, {{0}, {3}, {-3}, {1}}},
    {"two_updates", two_updates, {{0, "rw"}, {5, "rw"}}},
    {"wide_first", wide_first, {{0, "r", 8}, {4, "w"}}},
    {"wide_last", wide_last, {{0}, {4, "w", 8}}},
    {"wide_middle", wide_middle, {{-4, "r", 4}, {0, "w", 8}, {5, "w", 2}}},
    {"pointer_walk", pointer_walk, {{0, "r", 1, 4}}},
    {"interleaved", interleaved,
     {{1, "r", 1, 2}, {2, "r", 1, 1, true}, {0, "r", 1, 1, true}}},
    {"after_largest", after_largest,
     {{0, "w", 1, 1, false, true}, {1, "w"}}, 0,
     {{5, 0, 1}, {61, 0, 1}, {62, 0, 1}, {63, 0, 1}, {70, 0, 1}}},
    {"table_lookup", table_lookup, {{0, "r", 1, 16}, {0, "r", 1, 16, true}}},
    {"loop_break", loop_break, {{0, "r", 1, 7}}},
    {"loop_walk", loop_walk, {{0, "r", 1, 8}}},
    {"conditional", conditional, {{0}}},
    {"call_returns", call<0>, {{0, "r", 1, 4}}},
    {"call_exits", call<1>, {{0, "r", 1, 2}}},
    {"call_throws", call<2>, {{0, "r", 1, 2}}},
    {"wrapping_index", wrapping_index, {{0}, {-0xffffffffL}}},
    {"far_apart", far_apart, {{0}, {1L << 40}}},
    {"stack", stack, {}},
    // Null has no bounds: accesses on both sides of it are not reported.
    {"null_forward", forward, {{0}}, 0, {{0, 0, 1}}, Null},
    {"null_out_of_order", out_of_order, {{0}}, 0, {{0, 0, 1}}, Null},
};

static char *map() {
  long guard = 1 << 16;
  char *p = (char *)mmap(nullptr, 2 * guard + MappingSize, PROT_NONE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  assert(p != MAP_FAILED);
  if (mprotect(p + guard, MappingSize, PROT_READ | PROT_WRITE))
    abort();
  return p + guard + MappingSize / 2;
}

static char *base, *other, *mapping;
static long slot; // Size of the slots of both objects.
static bool whole, exact;

// Whether an access at a distance from the base is an error. An annotated one
// has the slot of its address in the first iteration.
static bool isBad(const Case &c, const Access &access, long distance,
                  long firstDistance) {
  long low = 0, high = slot - 1; // The last byte of a slot is reserved.
  if (c.memory == Mapping) {
    low = -MappingSize / 2;
    high = MappingSize / 2;
  }
  if (c.memory == Null)
    high = 0;
  if (c.memory == Unlimited)
    return false;
  for (; access.annotated && firstDistance >= low + slot; low += slot)
    high += slot;
  for (; access.annotated && firstDistance < low; low -= slot)
    high -= slot;
  return distance < low || distance + (whole ? access.width : 1) > high;
}

static bool test(const Case &c, const Run &run) {
  ChildResult child = runInChild([&] {
    char *start = c.memory == Object    ? base
                  : c.memory == Mapping ? mapping
                                        : nullptr;
    try {
      opaque(c.function(opaque(start), other, run.offset, run.n));
    } catch (int) {
    }
  });
  const char *report = strstr(child.errors, "out-of-bounds error");
  const char *result = report ? "error" : child.status ? "crash" : "ok";
  printf("%s offset=%ld n=%ld %s", c.name, run.offset, run.n, result);

  char operation = 0;
  unsigned long pointer = 0;
  if (report)
    sscanf(report, "%*[^=]= %c%*[^=]= 0x%lx", &operation, &pointer);
  bool expected = false, found = false;
  for (Access access : c.accesses)
    for (; access.count--; access.start += access.width) {
      unsigned long first = run.offset + run.first + access.start;
      // Every loop that makes more iterations has left the object by then.
      for (unsigned long i = 0; i < run.iterations && i < 20000; i++)
        expected |= isBad(c, access, first + i * c.stride, first);
      unsigned long blamed = pointer - untag(access.other ? other : base);
      // Addresses wrap around, so this is modulo 2^64.
      unsigned long travel = c.stride < 0 ? first - blamed : blamed - first;
      unsigned long step = c.stride ? labs(c.stride) : ULONG_MAX;
      found |= strchr(access.operations, operation) && travel % step == 0 &&
               travel / step < run.iterations &&
               isBad(c, access, blamed, first);
    }
  const char *failure = c.memory == Object ? "error" : "crash";
  bool ok = true;
  // The optimizer may assume that a loop ends.
  if (exact || (whole && run.iterations != Endless))
    ok = !strcmp(result, expected ? failure : "ok");
  if (!ok)
    printf(" WRONG RESULT");
  if (exact && report && !found) {
    printf(" WRONG ACCESS: %c at %ld", operation, (long)(pointer - untag(base)));
    ok = false;
  }
  printf("\n");
  return ok;
}

int main(int argc, char **argv) {
  for (int i = 1; i < argc; i++) {
    exact |= !strcmp(argv[i], "exact");
    whole |= !strcmp(argv[i], "whole");
  }
  // The neighbours absorb overflows that are missed.
  char *p[4];
  for (char *&q : p) {
    q = (char *)calloc(1, 63);
    assert(q && !__flexfat_get_offset(address(q)));
  }
  base = p[1];
  other = p[2];
  other[3] = 1;
  slot = slotSize(base);
  mapping = map();

  bool ok = true;
  for (const Case &c : cases) {
    for (const Run &run : c.runs)
      ok &= test(c, run);
    if (!c.runs.size())
      for (long end : {0L, slot - 1})
        for (long distance : {-17, -16, -15, -9, -8, -7, -5, -4, -3, -2, -1, 0,
                              1, 2, 3, 4})
          ok &= test(c, {end + distance, 0, 1});
  }
  return !ok;
}
