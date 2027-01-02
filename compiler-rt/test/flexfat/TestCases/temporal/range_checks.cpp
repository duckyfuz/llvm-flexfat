// Loops and groups of accesses whose object is freed before or during them. One
// check for several accesses must report an error exactly when a check for each
// access would have, and must blame the same access.
//
// At -O1 the results must match the table below. At -O3, accesses may be merged
// or reordered first, so the results are compared with those of separate checks.
//
// RUN: %clangxx_flexfat -O1 -pthread %s -o %t
// RUN: %run %t exact
// RUN: %clangxx_flexfat -O3 -pthread -fno-sanitize-flexfat-range-checks %s -o %t
// RUN: %run %t > %t.expected
// RUN: %clangxx_flexfat -O3 -pthread %s -o %t
// RUN: %run %t | diff %t.expected -

#include "../flexfat_test.h"

#include <limits.h>
#include <pthread.h>
#include <sys/mman.h>

// The offset is separate because passing an out-of-bounds pointer is itself an
// error, which would hide the access checks.
#define ACCESSES __attribute__((noinline)) static long

const size_t Size = 100;
static char *victim;  // The object under test.
static char *healthy; // Another one, which is never freed.
char *replacement;    // Result of the last allocation in a loop.
static long release_at = -1;
static long *steps; // Shared with the parent process.

// Functions that run during a loop, or between two accesses. Most of them always
// return, which lets the bounds be checked early, but not the tag.
#define STEP __attribute__((noinline)) static void
STEP step_nothing(long i) { *steps = i + 1; }
STEP step_free(long i) {
  *steps = i + 1;
  if (i == release_at)
    free(victim);
}
STEP step_reuse(long i) {
  *steps = i + 1;
  if (i == release_at) {
    free(victim);
    replacement = (char *)malloc(Size);
    if (untag(replacement) != untag(victim))
      *steps = -1; // An abort() here would keep the bounds check in the loop.
  }
}
STEP step_realloc(long i) {
  *steps = i + 1;
  if (i == release_at)
    replacement = (char *)realloc(victim, 1000);
}
static void *free_victim(void *) {
  free(victim);
  return nullptr;
}
// Creating a thread might not return, so this one blocks every range check.
STEP step_thread(long i) {
  *steps = i + 1;
  if (i == release_at) {
    pthread_t thread;
    if (pthread_create(&thread, nullptr, free_victim, nullptr) ||
        pthread_join(thread, nullptr))
      abort();
  }
}

// These only read memory, but wait for a thread that frees the object. Without
// no_sanitize, they would lose the attributes that say so.
static int ready;
int result;
__attribute__((noinline, pure, no_sanitize("flexfat"))) static int
wait_pure(const int *flag, int i) {
  int value;
  while (!(value = __atomic_load_n(flag, __ATOMIC_ACQUIRE)))
    ;
  return value + i;
}
// LLVM infers that this one only reads.
__attribute__((noinline)) static int wait_asm(const int *flag, int i) {
  int value;
  asm("1: ldar %w0, [%1]\n cbz %w0, 1b" : "=&r"(value) : "r"(flag), "m"(*flag));
  return value + i;
}
#define WAIT_PURE(I) result = wait_pure(&ready, I)
#define WAIT_ASM(I) result = wait_asm(&ready, I)
static void *free_later(void *) {
  usleep(300000); // Enough to reach the first access.
  free(victim);
  __atomic_store_n(&ready, 1, __ATOMIC_RELEASE);
  return nullptr;
}

ACCESSES up(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 0; i < n; i++)
    p[i] += 1;
  return 0;
}
ACCESSES store_up(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 0; i < n; i++)
    p[i] = i;
  return 0;
}
ACCESSES down(char *base, long offset, long n) {
  char *p = base + offset;
  long sum = 0;
  for (long i = n - 1; i >= 0; i--)
    sum = sum * 3 + p[i];
  return sum;
}
ACCESSES ints_down(char *base, long offset, long n) {
  int *p = (int *)(base + offset);
  for (long i = n - 1; i >= 0; i--)
    p[i] = i;
  return 0;
}
ACCESSES strided(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 0; i < n; i += 3)
    p[i] ^= 1;
  return 0;
}
ACCESSES same_address(char *base, long offset, long n) {
  volatile char *p = base + offset;
  for (long i = 0; i < n; i++)
    (void)p[4];
  return 0;
}
// The first access is neither the lowest nor the highest.
ACCESSES stencil(char *base, long offset, long n) {
  char *p = base + offset;
  long sum = 0;
  for (long i = 1; i < n; i++)
    sum = sum * 3 + p[i] + 5 * p[i - 1] + 7 * p[i + 1];
  return sum;
}
ACCESSES conditional(char *base, long offset, long n) {
  char *p = base + offset;
  long sum = 0;
  for (long i = 0; i < n; i++) {
    sum = sum * 3 + p[i];
    if (sum % 5 == 2)
      p[i] = 1;
  }
  return sum;
}
ACCESSES nested(char *base, long offset, long n) {
  char *p = base + offset;
  for (long row = 0; row < n / 8; row++)
    for (long i = 0; i < 8; i++)
      p[row * 8 + i] += 1;
  return 0;
}
ACCESSES copy_from(char *base, long offset, long n) {
  char *from = base + offset, *to = healthy;
  for (long i = 0; i < n; i++)
    to[i] = from[i] * 3 + 1;
  return 0;
}
ACCESSES copy_to(char *base, long offset, long n) {
  char *from = healthy, *to = base + offset;
  for (long i = 0; i < n; i++)
    to[i] = from[i] * 3 + 1;
  return 0;
}
// The second iteration has the address of the first, except for its top byte.
ACCESSES top_byte_stride(char *base, long offset, long n) {
  char *p = base + offset;
  long sum = 0;
  for (long i = 0; i < n; i++)
    sum = sum * 3 + p[i << 56];
  return sum;
}

#define CALL_LOOP(NAME, STEP)                                                  \
  ACCESSES NAME##_after(char *base, long offset, long n) {                     \
    char *p = base + offset;                                                   \
    long sum = 0;                                                              \
    for (long i = 0; i < n; i++) {                                             \
      sum = sum * 3 + p[i];                                                    \
      STEP(i);                                                                 \
    }                                                                          \
    return sum;                                                                \
  }                                                                            \
  ACCESSES NAME##_before(char *base, long offset, long n) {                    \
    char *p = base + offset;                                                   \
    for (long i = n - 1; i >= 0; i--) {                                        \
      STEP(i);                                                                 \
      p[i] = 1;                                                                \
    }                                                                          \
    return 0;                                                                  \
  }                                                                            \
  ACCESSES NAME##_between(char *base, long offset, long) {                     \
    char *p = base + offset;                                                   \
    long sum = p[0];                                                           \
    STEP(0);                                                                   \
    sum += 3 * p[2];                                                           \
    STEP(1);                                                                   \
    p[1] = 1;                                                                  \
    STEP(2);                                                                   \
    return sum;                                                                \
  }
CALL_LOOP(nothing, step_nothing)
CALL_LOOP(free, step_free)
CALL_LOOP(reuse, step_reuse)
CALL_LOOP(realloc, step_realloc)
CALL_LOOP(thread, step_thread)
CALL_LOOP(wait_pure, WAIT_PURE)
CALL_LOOP(wait_asm, WAIT_ASM)

ACCESSES inline_free(char *base, long offset, long n) {
  char *p = base + offset;
  long sum = 0;
  for (long i = 0; i < n; i++) {
    sum = sum * 3 + p[i];
    if (i == release_at)
      free(victim);
    *steps = i + 1;
  }
  return sum;
}
ACCESSES inline_realloc(char *base, long offset, long n) {
  char *p = base + offset;
  for (long i = 0; i < n; i++) {
    p[i] = 1;
    if (i == release_at)
      replacement = (char *)realloc(victim, 1000);
    *steps = i + 1;
  }
  return 0;
}

ACCESSES group(char *base, long offset, long) {
  char *p = base + offset;
  return p[2] + 3 * p[0] + 5 * p[5];
}
ACCESSES group_far(char *base, long offset, long) {
  char *p = base + offset;
  p[0] = 1;
  step_free(0);
  p[4096] = 2;
  return 0;
}
ACCESSES group_store(char *base, long offset, long) {
  char *p = base + offset;
  int wide = 1;
  __builtin_memcpy(p + 4, &wide, 4);
  return p[0] + 3 * p[9];
}
ACCESSES group_two(char *base, long offset, long) {
  char *p = base + offset, *q = healthy;
  long sum = q[1] + 3 * p[3];
  return sum + 5 * q[0] + 7 * p[1];
}
// The compiler knows the size of the object.
ACCESSES group_local(char *, long offset, long) {
  char *p = (char *)malloc(Size);
  opaque(p);
  free(p);
  fprintf(stderr, "object 0x%zx\n", (size_t)address(p));
  return p[offset] + 3 * p[offset + 1] + 5 * p[1];
}

enum State {
  Live,
  Freed,
  Reused, // Freed, and the slot allocated again.
  Reallocated,
  FreedLater, // By another thread.
  Null,
  Mapping,
  Global,
  Stack,
};
const char *states[] = {"live",        "freed",       "reused",
                        "reallocated", "freed later", "null",
                        "mapping",     "global",      "stack"};

struct Case {
  const char *name;
  long (*run)(char *, long, long);
  State state;
  long offset;
  long n;
  const char *expected; // Kind, operation, width, and distance from the object.
  long steps = -1;      // Calls that must have happened at -O1, if any.
  long release_at = -1;
  bool either = false; // Has several errors, and either may be found.
} cases[] = {
    {"up", up, Live, 0, 64, "ok"},
    {"up", up, Freed, 0, 64, "temporal read 1 at 0"},
    {"up", up, Freed, 16, 64, "temporal read 1 at 16"},
    {"up", up, Reused, 0, 64, "temporal read 1 at 0"},
    {"up", up, Reallocated, 0, 64, "temporal read 1 at 0"},
    {"up", up, Freed, 0, 1, "temporal read 1 at 0"},
    {"up", up, Freed, 0, 0, "ok"},
    {"up", up, Freed, 0, -1, "ok"},
    {"up", up, Live, 0, 4096, "bounds"},
    {"up", up, Live, -200, 64, "bounds"},
    {"up", up, Live, 0, 1L << 57, "bounds"},
    {"up", up, Live, 0, LONG_MAX, "bounds"},
    {"up", up, Live, 1L << 56, 64, "error", -1, -1, true},
    {"up", up, Live, -(1L << 56), 64, "error", -1, -1, true},
    {"up", up, Freed, 0, 4096, "error", -1, -1, true},
    {"up", up, Freed, -200, 64, "error", -1, -1, true},
    {"up", up, Null, 0, 64, "segfault"},
    {"up", up, Null, 0, 0, "ok"},
    {"up", up, Null, -8, 64, "temporal read 1 at -8"},
    {"up", up, Mapping, -4096, 8192, "ok"},
    {"up", up, Mapping, 0, LONG_MAX, "segfault"},
    {"up", up, Global, 0, 64, "ok"},
    {"up", up, Stack, 0, 64, "ok"},
    {"store_up", store_up, Live, 0, 64, "ok"},
    {"store_up", store_up, Freed, 8, 64, "temporal write 1 at 8"},
    {"store_up", store_up, Reused, 0, 64, "temporal write 1 at 0"},
    {"store_up", store_up, Live, 0, 4096, "bounds"},
    {"down", down, Live, 0, 64, "ok"},
    {"down", down, Freed, 0, 64, "temporal read 1 at 63"},
    {"down", down, Freed, 16, 64, "temporal read 1 at 79"},
    {"down", down, Reused, 0, 64, "temporal read 1 at 63"},
    {"down", down, Freed, 0, 0, "ok"},
    {"down", down, Live, 0, 4096, "bounds"},
    {"down", down, Live, -200, 256, "bounds"},
    {"down", down, Null, 0, 0, "ok"},
    {"down", down, Global, 0, 64, "ok"},
    {"down", down, Mapping, -4096, 8192, "ok"},
    {"ints_down", ints_down, Live, 0, 16, "ok"},
    {"ints_down", ints_down, Freed, 4, 16, "temporal write 4 at 64"},
    {"strided", strided, Live, 0, 64, "ok"},
    {"strided", strided, Freed, 1, 64, "temporal read 1 at 1"},
    {"same_address", same_address, Live, 0, 64, "ok"},
    {"same_address", same_address, Freed, 0, 64, "temporal read 1 at 4"},
    {"same_address", same_address, Freed, 0, 0, "ok"},
    {"same_address", same_address, Live, 4096, 64, "bounds"},
    {"stencil", stencil, Live, 0, 64, "ok"},
    {"stencil", stencil, Freed, 0, 64, "temporal read 1 at 1"},
    {"conditional", conditional, Live, 0, 64, "ok"},
    {"conditional", conditional, Freed, 0, 64, "temporal read 1 at 0"},
    {"nested", nested, Live, 0, 64, "ok"},
    {"nested", nested, Freed, 0, 64, "temporal read 1 at 0"},
    {"nested", nested, Freed, 0, 7, "ok"},
    {"copy_from", copy_from, Live, 0, 64, "ok"},
    {"copy_from", copy_from, Freed, 0, 64, "temporal read 1 at 0"},
    {"copy_from", copy_from, Live, 0, 4096, "bounds"},
    {"copy_from", copy_from, Mapping, 0, 64, "ok"},
    {"copy_to", copy_to, Live, 0, 64, "ok"},
    {"copy_to", copy_to, Freed, 0, 64, "temporal write 1 at 0"},
    {"copy_to", copy_to, Reused, 5, 64, "temporal write 1 at 5"},
    {"top_byte_stride", top_byte_stride, Live, 3, 1, "ok"},
    {"top_byte_stride", top_byte_stride, Live, 3, 2, "error", -1, -1, true},
    {"top_byte_stride", top_byte_stride, Freed, 3, 1, "temporal read 1 at 3"},

    // The call in iteration 9 frees the object.
    {"nothing_after", nothing_after, Live, 0, 64, "ok", 64},
    {"nothing_after", nothing_after, Freed, 0, 64, "temporal read 1 at 0", 0},
    {"nothing_after", nothing_after, Live, 0, 4096, "bounds", 0},
    {"free_after", free_after, Live, 0, 64, "temporal read 1 at 10", 10, 9},
    {"free_after", free_after, Live, 16, 64, "temporal read 1 at 26", 10, 9},
    {"free_after", free_after, Live, 0, 10, "ok", 10, 9},
    {"free_after", free_after, Live, 0, 0, "ok", 0, 9},
    {"free_after", free_after, Live, 0, 4096, "bounds", 0, 9, true},
    {"reuse_after", reuse_after, Live, 0, 64, "temporal read 1 at 10", 10, 9},
    {"realloc_after", realloc_after, Live, 0, 64, "temporal read 1 at 10", 10,
     9},
    {"thread_after", thread_after, Live, 0, 64, "temporal read 1 at 10", 10, 9},
    {"wait_pure_after", wait_pure_after, FreedLater, 0, 64,
     "temporal read 1 at 1"},
    {"wait_asm_after", wait_asm_after, FreedLater, 0, 64,
     "temporal read 1 at 1"},
    // These loops count down.
    {"nothing_before", nothing_before, Live, 0, 64, "ok", 1},
    {"nothing_before", nothing_before, Live, 0, 4096, "bounds"},
    {"free_before", free_before, Live, 0, 64, "temporal write 1 at 9", 10, 9},
    {"reuse_before", reuse_before, Live, 0, 64, "temporal write 1 at 9", 10, 9},
    {"realloc_before", realloc_before, Live, 0, 64, "temporal write 1 at 9", 10,
     9},
    {"thread_before", thread_before, Live, 0, 64, "temporal write 1 at 9", 10,
     9},
    {"inline_free", inline_free, Live, 0, 64, "temporal read 1 at 10", 10, 9},
    {"inline_free", inline_free, Live, 0, 10, "ok", 10, 9},
    {"inline_realloc", inline_realloc, Live, 0, 64, "temporal write 1 at 10",
     10, 9},

    {"nothing_between", nothing_between, Live, 0, 0, "ok", 3},
    {"nothing_between", nothing_between, Freed, 0, 0, "temporal read 1 at 0",
     0},
    {"nothing_between", nothing_between, Live, 4096, 0, "bounds", 0},
    {"free_between", free_between, Live, 0, 0, "temporal read 1 at 2", 1, 0},
    {"free_between", free_between, Live, 8, 0, "temporal write 1 at 9", 2, 1},
    {"free_between", free_between, Live, 0, 0, "ok", 3, 2},
    {"reuse_between", reuse_between, Live, 0, 0, "temporal read 1 at 2", 1, 0},
    {"realloc_between", realloc_between, Live, 0, 0, "temporal read 1 at 2", 1,
     0},
    {"thread_between", thread_between, Live, 0, 0, "temporal read 1 at 2", 1,
     0},
    {"wait_pure_between", wait_pure_between, FreedLater, 0, 0,
     "temporal read 1 at 2"},
    {"wait_asm_between", wait_asm_between, FreedLater, 0, 0,
     "temporal read 1 at 2"},
    // The bounds are checked first even if a call could free the object.
    {"group_far", group_far, Live, 0, 0, "bounds", 0},
    {"group", group, Live, 0, 0, "ok"},
    {"group", group, Freed, 0, 0, "temporal read 1 at 2"},
    {"group", group, Freed, 16, 0, "temporal read 1 at 18"},
    {"group", group, Reused, 0, 0, "temporal read 1 at 2"},
    {"group", group, Reallocated, 0, 0, "temporal read 1 at 2"},
    {"group", group, Live, 4096, 0, "bounds"},
    {"group", group, Live, 1L << 56, 0, "error", -1, -1, true},
    {"group", group, Null, 0, 0, "segfault"},
    {"group", group, Null, -8, 0, "temporal read 1 at -6"},
    // Some of these addresses are above null, and some wrap around below it.
    {"group", group, Null, -1, 0, "error", -1, -1, true},
    {"group", group, Mapping, 0, 0, "ok"},
    {"group", group, Global, 0, 0, "ok"},
    {"group", group, Stack, 0, 0, "ok"},
    {"group_store", group_store, Live, 0, 0, "ok"},
    {"group_store", group_store, Freed, 0, 0, "temporal write 4 at 4"},
    {"group_two", group_two, Live, 0, 0, "ok"},
    {"group_two", group_two, Freed, 0, 0, "temporal read 1 at 3"},
    {"group_two", group_two, Live, 4096, 0, "bounds"},
    {"group_local", group_local, Live, 7, 0, "temporal read 1 at 7"},
};

static char *map() {
  long half = 4096 * 16, guard = 1 << 16;
  char *p = (char *)mmap(nullptr, 2 * guard + 2 * half, PROT_NONE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  assert(p != MAP_FAILED);
  if (mprotect(p + guard, 2 * half, PROT_READ | PROT_WRITE))
    abort();
  return p + guard + half;
}

static char global[Size];

static void run(const Case &c) {
  char stack[Size] = {};
  char *p = (char *)calloc(1, Size);
  healthy = (char *)calloc(1, Size);
  pthread_t thread;
  if (!p || !healthy)
    abort();
  victim = p;
  release_at = c.release_at;
  switch (c.state) {
  case Live:
    break;
  case Freed:
    free(p);
    break;
  case Reused:
    free(p);
    if (untag(opaque(malloc(Size))) != untag(p))
      abort();
    break;
  case Reallocated:
    opaque(realloc(p, 1000));
    break;
  case FreedLater:
    if (pthread_create(&thread, nullptr, free_later, nullptr))
      abort();
    break;
  case Null:
    p = nullptr;
    break;
  case Mapping:
    p = map();
    break;
  case Global:
    p = global;
    break;
  case Stack:
    p = stack;
    break;
  }
  victim = p;
  fprintf(stderr, "object 0x%zx\n", (size_t)address(p));
  opaque(c.run(opaque(p), c.offset, c.n));
}

int main(int argc, char **argv) {
  bool exact = argc == 2, ok = true;
  steps = (long *)mmap(nullptr, sizeof(long), PROT_READ | PROT_WRITE,
                       MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  assert(steps != MAP_FAILED);
  for (const Case &c : cases) {
    *steps = 0;
    ChildResult child = runInChild([&] { run(c); });

    char result[100] = "ok", operation[20];
    size_t object = 0, pointer = 0, width = 0;
    unsigned generation = 0, tag = 0;
    for (const char *s = child.errors; (s = strstr(s, "object 0x")); ++s)
      sscanf(s, "object 0x%zx", &object);
    if (const char *report = strstr(child.errors, "temporal violation")) {
      sscanf(report,
             "%*[^=]= %19[a-z], tagged address = 0x%zx, raw slot base = %*x "
             "current generation = %u, pointer tag = %u, access size = %zu",
             operation, &pointer, &generation, &tag, &width);
      snprintf(result, sizeof(result), "temporal %s %zu at %ld%s", operation,
               width, (long)(pointer - object),
               generation == tag ? " with the right tag" : "");
    } else if (strstr(child.errors, "out-of-bounds error")) {
      strcpy(result, "bounds");
    } else if (child.status) {
      strcpy(result, child.status == W_EXITCODE(SegfaultStatus, 0) ? "segfault"
                                                                   : "failure");
    }
    if (c.either && strcmp(result, "ok") &&
        (!exact || strcmp(result, c.expected)))
      strcpy(result, "error");
    printf("%s %s offset=%ld n=%ld release=%ld: %s", c.name, states[c.state],
           c.offset, c.n, c.release_at, result);
    if (exact &&
        (strcmp(result, c.expected) || (c.steps >= 0 && *steps != c.steps))) {
      printf(" WRONG after %ld steps, not %s after %ld", *steps, c.expected,
             c.steps);
      ok = false;
    }
    printf("\n");
  }
  return !ok;
}
