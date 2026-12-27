// LowFat allocator port, adapted to FlexFat's region and interceptor ABI.
// Derived from lowfat_malloc.c, Gregory J. Duck.
// Copyright (c) 2017 The National University of Singapore.
// All rights reserved. University of Illinois/NCSA Open Source License;
// see LICENSE.lowfat for the license, conditions and disclaimer.
//
// Included inside namespace __flexfat, after the temporal metadata helpers.

class RegionLock {
  RegionAllocator &info;

public:
  explicit RegionLock(RegionAllocator &info) : info(info) {
    CHECK_EQ(pthread_mutex_lock(&info.mutex), 0);
  }
  ~RegionLock() { CHECK_EQ(pthread_mutex_unlock(&info.mutex), 0); }
};

static uptr PagesBase(uptr ptr) {
  return RoundDownTo(ptr, GetPageSizeCached());
}

static uptr PagesSize(uptr ptr, uptr size) {
  return RoundUpTo(ptr - PagesBase(ptr) + size, GetPageSizeCached());
}

static uptr BigObjectSize() { return 3 * GetPageSizeCached(); }

// LowFat blocks the unused pages of every big object. Each protection change
// costs a kernel mapping, so many smaller slots would exhaust
// vm.max_map_count. Only block pages in slots of at least this size.
static constexpr uptr kMinProtectedSlotSize = 1 << 20;

static bool HasProtectedPages(uptr slot_size) {
  return slot_size >= Max(kMinProtectedSlotSize, BigObjectSize());
}

// LowFat's generated heap selector requires size < class size. FlexFat's
// corrected reciprocal base recovery needs no additional precision padding.
uptr AllocationClass(uptr size) {
  if (size == ~(uptr)0)
    return kNumSizeClasses;
  return SizeClassIndex(size + 1);
}

static bool InitMemoryRegions() {
#ifdef FLEXFAT_TBI_PRIOR_BYTE
  const uptr page = GetPageSizeCached();
  if (reinterpret_cast<uptr>(MmapFixedNoAccess(kRegionBase - page, page,
                                               "flexfat_prior_byte_guard")) !=
          kRegionBase - page ||
      !MprotectReadOnly(kRegionBase - page, page))
    return false;
#endif
  for (uptr i = 0; i < kNumSizeClasses; ++i) {
    uptr start = GetRegionStart(i);
    if (reinterpret_cast<uptr>(
            MmapFixedNoAccess(start, kRegionSize, "flexfat_region")) != start)
      return false;
#ifdef FLEXFAT_TBI_PRIOR_BYTE
    // Instrumentation can read base - 1 at a region boundary, even before
    // that region has allocated a slot. Keep the zero sentinel addressable.
    if (!MprotectReadWrite(start + kRegionSize - page, page))
      return false;
#endif

    u32 offset;
    if (!GetRandom(&offset, sizeof(offset)))
      return false;
    // LowFat uses a 32-bit random offset in its larger heap regions. Limit
    // that offset for FlexFat's 4 GiB POW2 regions so all classes still fit.
    uptr mask = Min<uptr>(0xffffffffULL, kRegionSize / 8 - 1);
    uptr size = SizeClassToSize(i);
    uptr first = start + (offset & mask) + size + GetPageSizeCached();
    first -= first % size;
    RegionAllocator &info = region_allocators[i];
    if (pthread_mutex_init(&info.mutex, nullptr))
      return false;
    info.freelist = nullptr;
    info.freeptr = first;
    info.endptr = start + kRegionSize;
    info.accessptr = PagesBase(first);
  }
  return true;
}

#if defined(FLEXFAT_TBI_LAST_BYTE) || defined(FLEXFAT_TBI_PRIOR_BYTE)
// Only fresh slots need this: free never reclaims the metadata page. Fresh
// payload mappings normally already cover the tag too; avoid an mprotect
// syscall on small allocations.
static bool MakeTagAccessible(uptr base, uptr size, uptr access_end) {
#ifdef FLEXFAT_TBI_PRIOR_BYTE
  uptr tag = base - 1;
#else
  uptr tag = base + size - 1;
#endif
  uptr page = PagesBase(tag);
  if (page < PagesBase(base) || page >= access_end)
    return MprotectReadWrite(page, GetPageSizeCached());
  return true;
}
#endif

// Like lowfat_free(), keep the first page for the intrusive free-list node
// and return the complete remaining pages to the OS. In-slot TBI generations
// must survive both MADV_DONTNEED and PROT_NONE, including the next slot's
// generation in prior-byte mode.
static void ReleaseSlotPages(uptr base, uptr size) {
  if (size < BigObjectSize())
    return;
  uptr begin = PagesBase(base) + GetPageSizeCached();
  uptr end = PagesBase(base + size);
#if defined(FLEXFAT_TBI_LAST_BYTE) || defined(FLEXFAT_TBI_PRIOR_BYTE)
  end = Min(end, PagesBase(base + size - 1));
#endif
  if (begin < end) {
    ReleaseMemoryPagesToOS(begin, end);
    // Blocking freed pages is best effort: it fails at the mapping limit.
    if (HasProtectedPages(size))
      (void)MprotectNoAccess(begin, end - begin);
  }
}

bool MakeAllocationAccessible(uptr ptr) {
  uptr base = GetBase(ptr);
  uptr size = GetSize(ptr);
  return !HasProtectedPages(size) ||
         MprotectReadWrite(PagesBase(base), PagesSize(base, size));
}

// This is lowfat_malloc_index(): free-list first, then fresh space. No payload
// clearing or right-biased placement. The interceptor owns libc fallback, which
// also covers slots whose pages cannot be made accessible.
static void *AllocateFromClass(uptr index, uptr size) {
  if (index >= kNumSizeClasses)
    return nullptr;
  uptr alloc_size = SizeClassToSize(index);
  RegionAllocator &info = region_allocators[index];
  uptr base;
  {
    RegionLock lock(info);
    if (FreeBlock *block = info.freelist) {
      base = reinterpret_cast<uptr>(block);
      if (HasProtectedPages(alloc_size)) {
        uptr begin = PagesBase(base) + GetPageSizeCached();
        uptr end = PagesBase(base) + PagesSize(base, size);
        if (begin < end && !MprotectReadWrite(begin, end - begin))
          return nullptr;
      }
      info.freelist = block->next;
    } else {
      base = info.freeptr;
      if (base > info.endptr - alloc_size)
        return nullptr;
      uptr access_end = info.accessptr;
      if (base + alloc_size > access_end) {
        uptr begin = PagesBase(base);
        uptr used = HasProtectedPages(alloc_size) ? size : alloc_size;
        uptr bytes = Max(PagesSize(base, used), BigObjectSize());
        bytes = Min(bytes, info.endptr - begin);
        if (!MprotectReadWrite(begin, bytes))
          return nullptr;
        access_end = begin + bytes;
      }
#if defined(FLEXFAT_TBI_LAST_BYTE) || defined(FLEXFAT_TBI_PRIOR_BYTE)
      if (!MakeTagAccessible(base, alloc_size, access_end))
        return nullptr;
#endif
      info.accessptr = access_end;
      info.freeptr = base + alloc_size;
    }
#ifdef FLEXFAT_TEMPORAL_TBI
    uptr recovered_base;
    auto *entry = TemporalEntry(base, recovered_base);
    CHECK(entry);
    return reinterpret_cast<void *>(TagPointer(base, *entry));
#else
    return reinterpret_cast<void *>(base);
#endif
  }
}

void *Allocate(uptr size) {
  return AllocateFromClass(AllocationClass(size), size);
}

// Interior-free checks need every allocation to start its slot. Without them,
// follow lowfat_posix_memalign(): use the minimum-alignment allocation
// directly, choose an alignment-sized slot for small objects, otherwise
// overallocate and return an aligned interior pointer. Preserve a TBI tag while
// rounding.
void *AllocateAligned(uptr size, uptr alignment) {
  CHECK(IsPowerOfTwo(alignment));
  if (alignment <= kMinSize)
    return Allocate(size);
#ifdef FLEXFAT_CHECK_INTERIOR_FREE
  // Slots sit at multiples of their class size, so a class whose size is a
  // multiple of the alignment has aligned slot bases.
  uptr index = AllocationClass(size);
  while (index < kNumSizeClasses &&
         !IsAligned(SizeClassToSize(index), alignment))
    ++index;
  return AllocateFromClass(index, Max(size, alignment - 1));
#else
  if (size < alignment)
    return Allocate(alignment - 1);
  if (size > ~(uptr)0 - (alignment - 1))
    return nullptr;
  void *ptr = Allocate(size + alignment - 1);
  if (!ptr)
    return nullptr;
  uptr raw = Untag(reinterpret_cast<uptr>(ptr));
  uptr aligned = RoundUpTo(raw, alignment);
  return reinterpret_cast<void *>(TagPointer(aligned, PointerTag((uptr)ptr)));
#endif
}
