// One check for a group of nearby accesses must report an error exactly when
// one of the per-access checks it replaces would have, and must blame an access
// that is itself out of bounds.
//
// The -O1 builds also compare each result with the accesses listed in the
// table below. Higher levels may merge accesses first, which changes what the
// default start-address checks can see, with or without groups.
//
// RUN: %clangxx_flexfat -O1 -DEXACT -fno-sanitize-flexfat-loop-range-checks %s -o %t.O1.off
// RUN: %clangxx_flexfat -O1 -DEXACT %s -o %t.O1.on
// RUN: %clangxx_flexfat -O1 -DEXACT -DWHOLE -fsanitize-flexfat-check-whole-access -fno-sanitize-flexfat-loop-range-checks %s -o %t.O1.whole.off
// RUN: %clangxx_flexfat -O1 -DEXACT -DWHOLE -fsanitize-flexfat-check-whole-access %s -o %t.O1.whole.on
// RUN: %clangxx_flexfat -O3 -fno-vectorize -fno-sanitize-flexfat-loop-range-checks %s -o %t.O3.off
// RUN: %clangxx_flexfat -O3 -fno-vectorize %s -o %t.O3.on
// RUN: %clangxx_flexfat -O3 -fno-sanitize-flexfat-loop-range-checks %s -o %t.vec.off
// RUN: %clangxx_flexfat -O3 %s -o %t.vec.on
// RUN: %clangxx_flexfat -O3 -fsanitize-flexfat-check-whole-access -fno-sanitize-flexfat-loop-range-checks %s -o %t.whole.off
// RUN: %clangxx_flexfat -O3 -fsanitize-flexfat-check-whole-access %s -o %t.whole.on
// RUN: %run %t.O1.off > %t.O1.expected
// RUN: %run %t.O1.on > %t.O1.actual
// RUN: diff %t.O1.expected %t.O1.actual
// RUN: %run %t.O1.whole.off > %t.O1.whole.expected
// RUN: %run %t.O1.whole.on > %t.O1.whole.actual
// RUN: diff %t.O1.whole.expected %t.O1.whole.actual
// RUN: %run %t.O3.off > %t.O3.expected
// RUN: %run %t.O3.on > %t.O3.actual
// RUN: diff %t.O3.expected %t.O3.actual
// RUN: %run %t.vec.off > %t.vec.expected
// RUN: %run %t.vec.on > %t.vec.actual
// RUN: diff %t.vec.expected %t.vec.actual
// RUN: %run %t.whole.off > %t.whole.expected
// RUN: %run %t.whole.on > %t.whole.actual
// RUN: diff %t.whole.expected %t.whole.actual
// RUN: FileCheck %s --implicit-check-not=WRONG < %t.O1.actual
// RUN: FileCheck %s --implicit-check-not=WRONG < %t.O1.whole.actual

#include "../flexfat_test.h"

#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

// The offset is separate because passing an out-of-bounds pointer is itself an
// error, which would hide the access checks. Both objects hold zeros, except
// that other[3] is 1.
#define GROUP __attribute__((noinline)) static long

template <typename T> static inline T load(const char *p) {
  T value;
  __builtin_memcpy(&value, p, sizeof(T));
  return value;
}
template <typename T> static inline void store(char *p, T value) {
  __builtin_memcpy(p, &value, sizeof(T));
}

GROUP forward(char *base, char *, long offset) {
  char *p = base + offset;
  return p[0] + 3 * p[1] + 5 * p[2];
}
GROUP out_of_order(char *base, char *, long offset) {
  char *p = base + offset;
  return p[0] + 3 * p[3] + 5 * p[-3] + 7 * p[1];
}
GROUP load_store(char *base, char *, long offset) {
  char *p = base + offset;
  p[0] += 1;
  p[5] ^= 3;
  return 0;
}
GROUP wide_first(char *base, char *, long offset) {
  char *p = base + offset;
  long wide = load<long>(p);
  p[4] = 1;
  return wide;
}
GROUP wide_last(char *base, char *, long offset) {
  char *p = base + offset;
  char narrow = p[0];
  store<long>(p + 4, 1);
  return narrow;
}
// The access that ends last is neither the first nor the last to start.
GROUP wide_middle(char *base, char *, long offset) {
  char *p = base + offset;
  int low = load<int>(p - 4);
  store<long>(p, 1);
  store<short>(p + 5, 2);
  return low;
}
GROUP pointer_walk(char *base, char *, long offset) {
  char *p = base + offset;
  long sum = *p++;
  sum += 3 * *p++;
  sum += 5 * *p++;
  sum += 7 * *p++;
  return sum;
}
GROUP interleaved(char *base, char *other, long offset) {
  char *p = base + offset;
  char *q = other + offset;
  long sum = p[1] + 3 * q[2];
  return sum + 5 * p[2] + 7 * q[0];
}

int table[256];
GROUP table_lookup(char *base, char *other, long offset) {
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
GROUP loop_break(char *base, char *other, long offset) {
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
GROUP loop_walk(char *base, char *other, long offset) {
  char *p = base + offset;
  long sum = 0;
  do {
    sum += *p++;
    sum += 3 * *p++;
  } while (!*other++);
  return sum;
}

// The second access is not reached.
GROUP conditional(char *base, char *other, long offset) {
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
template <int How> GROUP call(char *base, char *, long offset) {
  char *p = base + offset;
  long sum = p[0] + 3 * p[1];
  leave(How);
  return sum + 5 * p[2] + 7 * p[3];
}

// The index wraps around to zero, 4 GiB below the first access.
GROUP wrapping_index(char *base, char *other, long offset) {
  char *p = base + offset - 0xffffffffL;
  unsigned i = other[3] - 2u;
  return p[i] + 3 * p[i + 1];
}
GROUP far_apart(char *base, char *, long offset) {
  char *p = base + offset;
  return p[0] + 3 * p[1L << 40];
}
GROUP stack(char *, char *, long offset) {
  char local[8];
  opaque(&local[0]);
  local[0] = offset;
  local[1] = 1;
  local[7] = 2;
  opaque(&local[0]);
  return local[0] + local[7];
}

// The address of an annotated field is the result of a call, so its slot is
// recovered from that address. The other fields keep the slot of the base.
struct __attribute__((packed)) Fields {
  int low;
  int annotated __attribute__((annotate("")));
  int high;
};
GROUP annotated_first(char *base, char *, long offset) {
  Fields *p = (Fields *)(base + offset);
  long sum = p->annotated;
  return sum + 3 * p->low + 5 * p->high;
}
GROUP annotated_second(char *base, char *, long offset) {
  Fields *p = (Fields *)(base + offset);
  long sum = p->low;
  return sum + 3 * p->annotated + 5 * p->high;
}

// Bytes [start, start + width) relative to base + offset or other + offset.
struct Access {
  long start;
  long width = 1;
  bool other = false;
  bool annotated = false;
};

static std::vector<Access> bytes(long count, bool other = false) {
  std::vector<Access> result;
  for (long i = 0; i < count; i++)
    result.push_back({i, 1, other});
  return result;
}
static std::vector<Access> bytesOfBoth(long count) {
  std::vector<Access> result = bytes(count);
  for (Access access : bytes(count, true))
    result.push_back(access);
  return result;
}

struct {
  const char *name;
  long (*run)(char *, char *, long);
  std::vector<Access> accesses; // Those that are reached.
} groups[] = {
    {"forward", forward, bytes(3)},
    {"out_of_order", out_of_order, {{0}, {3}, {-3}, {1}}},
    {"load_store", load_store, {{0}, {5}}},
    {"wide_first", wide_first, {{0, 8}, {4}}},
    {"wide_last", wide_last, {{0}, {4, 8}}},
    {"wide_middle", wide_middle, {{-4, 4}, {0, 8}, {5, 2}}},
    {"pointer_walk", pointer_walk, bytes(4)},
    {"interleaved", interleaved, {{1}, {2, 1, true}, {2}, {0, 1, true}}},
    {"table_lookup", table_lookup, bytesOfBoth(16)},
    {"loop_break", loop_break, bytes(7)},
    {"loop_walk", loop_walk, bytes(8)},
    {"conditional", conditional, bytes(1)},
    {"call_returns", call<0>, bytes(4)},
    {"call_exits", call<1>, bytes(2)},
    {"call_throws", call<2>, bytes(2)},
    {"wrapping_index", wrapping_index, {{0}, {-0xffffffffL}}},
    {"far_apart", far_apart, {{0}, {1L << 40}}},
    {"stack", stack, {}},
    {"annotated_first", annotated_first, {{4, 4, false, true}, {0, 4}, {8, 4}}},
    {"annotated_second", annotated_second,
     {{0, 4}, {4, 4, false, true}, {8, 4}}},
};

#ifdef WHOLE
const bool whole = true;
#else
const bool whole = false;
#endif

int main() {
  // The neighbours absorb any overflow that the start-address checks miss.
  char *p[4];
  for (char *&q : p) {
    q = (char *)calloc(1, 63);
    assert(q);
  }
  char *base = p[1], *other = p[2];
  other[3] = 1;
  const long slot = untag(base) - __flexfat_get_offset(address(base));
  const long otherSlot = untag(other) - __flexfat_get_offset(address(other));
  // The last byte of a slot is reserved.
  const long bound = slotSize(base) - 1;
  const long distances[] = {-17, -16, -15, -9, -8, -7, -5, -4,
                            -3,  -2,  -1,  0,  1,  2,  3,  4};

  for (auto &group : groups)
    for (bool end : {false, true})
      for (long distance : distances) {
        long offset =
            slot + (end ? bound : 0) + distance - (long)untag(base);
        fflush(stdout);
        int fds[2];
        if (pipe(fds))
          abort();
        pid_t child = fork();
        if (!child) {
          dup2(fds[1], 2);
          close(fds[0]);
          close(fds[1]);
          try {
            opaque(group.run(base, other, offset));
          } catch (int) {
          }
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
        const char *result = !status ? "ok" : report ? "error" : "crash";
        printf("%s %s%+ld %s", group.name, end ? "end" : "start", distance,
               result);
#ifdef EXACT
        // Every access that is out of bounds may be the one reported.
        long pointer = 0;
        if (report)
          if (const char *line = strstr(report, "pointer   = "))
            pointer = strtol(line + strlen("pointer   = "), nullptr, 16) << 8 >> 8;
        bool expected = false, blamed = false;
        for (const Access &access : group.accesses) {
          long start =
              (long)untag(access.other ? other : base) + offset + access.start;
          long first = access.other ? otherSlot : slot;
          for (; access.annotated && start > first + bound; first += bound + 1)
            ;
          for (; access.annotated && start < first; first -= bound + 1)
            ;
          bool bad = start < first ||
                     start + (whole ? access.width : 1) > first + bound;
          expected |= bad;
          blamed |= bad && start == pointer;
        }
        if (strcmp(result, expected ? "error" : "ok"))
          printf(" WRONG RESULT");
        else if (expected && !blamed)
          printf(" WRONG ADDRESS");
#endif
        printf("\n");
      }

  // Null has no bounds: accesses on both sides of it are not reported. One at
  // -3 is the closest below it that never is.
  for (auto run : {forward, out_of_order}) {
    fflush(stdout);
    pid_t child = fork();
    if (!child) {
      // Exit at once: a core dump of the allocator's regions takes seconds.
      signal(SIGSEGV, [](int) { _exit(42); });
      opaque(run(opaque((char *)nullptr), other, 0));
      _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    printf("null %s\n",
           status == W_EXITCODE(42, 0) ? "segfault" : "WRONG RESULT");
  }
}

// CHECK: forward start-3 error
// CHECK: forward start-1 error
// CHECK: forward start+0 ok
// CHECK: forward end-3 ok
// CHECK: forward end-2 error
// CHECK: forward end+0 error
// CHECK: out_of_order start+2 error
// CHECK: out_of_order start+3 ok
// CHECK: out_of_order end-4 ok
// CHECK: out_of_order end-3 error
// CHECK: table_lookup start-1 error
// CHECK: table_lookup end-16 ok
// CHECK: table_lookup end-15 error
// CHECK: call_returns end-2 error
// CHECK: call_exits end-2 ok
// CHECK: call_exits end-1 error
// CHECK: call_throws end-2 ok
// CHECK: wrapping_index start+0 error
// CHECK: far_apart start+0 error
// CHECK: stack end+4 ok
// CHECK: annotated_first start-1 error
// CHECK: annotated_first start+0 ok
// CHECK: annotated_first end-15 ok
// CHECK: annotated_first end-7 error
// CHECK: null segfault
// CHECK: null segfault
