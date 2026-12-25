//===-- flexfat_allocator.h - FlexFat Allocator Internal Interface ----*- C++
//-*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Internal allocator interface shared between flexfat_rtl.cpp and
// flexfat_interceptors.cpp.
//
//===----------------------------------------------------------------------===//
#ifndef LF_ALLOCATOR_H
#define LF_ALLOCATOR_H

#include "sanitizer_common/sanitizer_flags.h"
#include "sanitizer_common/sanitizer_internal_defs.h"
#include "sanitizer_common/sanitizer_stacktrace.h"

// Capture the current call stack for a fatal report as `stack`.
#define GET_STACK_TRACE_FATAL_HERE                                             \
  UNINITIALIZED __sanitizer::BufferedStackTrace stack;                         \
  stack.Unwind(__sanitizer::StackTrace::GetCurrentPc(), GET_CURRENT_FRAME(),   \
               nullptr, common_flags()->fast_unwind_on_fatal)

namespace __flexfat {

using __sanitizer::uptr;

enum class InitState : unsigned { Uninitialized, Initializing, Ready };
bool IsReady();

// Allocate from a FlexFat region. The requested object's one-past pointer
// remains strictly inside the slot. Returns nullptr when no managed slot fits.
void *Allocate(uptr size);

// Allocate a managed slot with an aligned user pointer. It can be an interior
// pointer only when interior frees are not checked.
void *AllocateAligned(uptr size, uptr alignment);

// LowFat heap selector and realloc page handling.
uptr AllocationClass(uptr size);
void MakeAllocationAccessible(uptr ptr);

// Free a managed FlexFat allocation. Callers must classify foreign pointers.
void Deallocate(void *ptr);

// Report a managed pointer that does not start its slot.
#ifdef FLEXFAT_CHECK_INTERIOR_FREE
void CheckInteriorFree(uptr ptr, const char *operation);
#else
inline void CheckInteriorFree(uptr, const char *) {}
#endif

// Initialize interceptors (called from __flexfat_init).
void InitializeInterceptors();

} // namespace __flexfat

#endif // LF_ALLOCATOR_H
