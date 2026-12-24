; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s --check-prefixes=CHECK,%if flexfat-custom-config %{CUSTOM%} %else %{POW2%}

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

@global_byte = global i8 0

declare ptr @malloc(i64)
declare ptr @calloc(i64, i64)
declare ptr @realloc(ptr, i64)
declare ptr @strdup(ptr)
declare ptr @aligned_alloc(i64, i64)
declare ptr @_Znwm(i64)
declare ptr @_ZnwmSt11align_val_t(i64, i64)
declare ptr @unknown_pointer()
declare i32 @__gxx_personality_v0(...)

define i8 @argument(ptr %p, i64 %n) {
; CHECK-LABEL: @argument(
; CHECK: %flexfat.root.int = ptrtoint ptr %p to i64
; CHECK: %flexfat.region.raw = lshr i64 %flexfat.root.int, {{32|38}}
; CHECK: %flexfat.address.valid = icmp ult i64 %flexfat.root.int, 281474976710656
; CHECK: %flexfat.region = select i1 %flexfat.address.valid, i64 %flexfat.region.raw, i64 0
; CHECK: getelementptr inbounds i64, ptr {{.*}}, i64 %flexfat.region
; CHECK: [[SIZE:%.*]] = load i64
; POW2: and i64 %flexfat.root.int,
; CUSTOM: mul i128
; CUSTOM: [[QUOTIENT:%.*]] = trunc i128 {{.*}} to i64
; CUSTOM: [[CANDIDATE:%.*]] = mul i64 [[QUOTIENT]], [[SIZE]]
; CUSTOM: [[HIGH:%.*]] = icmp ugt i64 [[CANDIDATE]], %flexfat.root.int
; CUSTOM: [[ADJUST:%.*]] = zext i1 [[HIGH]] to i64
; CUSTOM: [[SLOT:%.*]] = sub i64 [[QUOTIENT]], [[ADJUST]]
; CUSTOM: %flexfat.base.int = mul i64 [[SLOT]], [[SIZE]]
; CHECK: %flexfat.base = inttoptr
; CHECK: %q = getelementptr i8, ptr %p, i64 %n
; CHECK: [[POINTER:%.*]] = ptrtoint ptr %q to i64
; CHECK: [[BASE:%.*]] = ptrtoint ptr %flexfat.base to i64
; CHECK: sub i64 [[POINTER]], [[BASE]]
  %q = getelementptr i8, ptr %p, i64 %n
  %v = load i8, ptr %q
  ret i8 %v
}

define i8 @reused_metadata(ptr %p, i64 %a, i64 %b) {
; CHECK-LABEL: @reused_metadata(
; CHECK: %flexfat.root.int = ptrtoint ptr %p to i64
; CHECK: load i64
; CHECK: %q1 = getelementptr
; CHECK-NOT: load i64
; CHECK-NOT: %flexfat.root.int{{[0-9]*}} = ptrtoint
; CHECK: call void @__flexfat_report_oob
; CHECK: %q2 = getelementptr
; CHECK-NOT: load i64
; CHECK-NOT: %flexfat.root.int{{[0-9]*}} = ptrtoint
; CHECK: call void @__flexfat_report_oob
; CHECK: ret i8
  %q1 = getelementptr i8, ptr %p, i64 %a
  %x = load i8, ptr %q1
  %q2 = getelementptr i8, ptr %q1, i64 %b
  %y = load i8, ptr %q2
  %sum = add i8 %x, %y
  ret i8 %sum
}

define i8 @loaded_pointer(ptr %slot) {
; CHECK-LABEL: @loaded_pointer(
; CHECK: %p = load ptr, ptr %slot
; CHECK-NEXT: %flexfat.root.int{{[0-9]*}} = ptrtoint ptr %p to i64
; CHECK-NOT: %flexfat.root.int{{[0-9]*}} = ptrtoint ptr %p to i64
  %p = load ptr, ptr %slot
  %x = load i8, ptr %p
  %q = getelementptr i8, ptr %p, i64 1
  %y = load i8, ptr %q
  %sum = add i8 %x, %y
  ret i8 %sum
}

define i8 @inttoptr(i64 %bits) {
; CHECK-LABEL: @inttoptr(
; CHECK: %p = inttoptr i64 %bits to ptr
; CHECK: ptrtoint ptr %p to i64
; CHECK: %v = load i8, ptr %p
  %p = inttoptr i64 %bits to ptr
  %v = load i8, ptr %p
  ret i8 %v
}

define i8 @extractvalue({ ptr } %aggregate) {
; CHECK-LABEL: @extractvalue(
; CHECK: %p = extractvalue { ptr } %aggregate, 0
; CHECK: ptrtoint ptr %p to i64
; CHECK: %v = load i8, ptr %p
  %p = extractvalue { ptr } %aggregate, 0
  %v = load i8, ptr %p
  ret i8 %v
}

define i8 @freeze(ptr %p) {
; CHECK-LABEL: @freeze(
; CHECK: ptrtoint ptr %p to i64
; CHECK: %frozen = freeze ptr %p
; CHECK: ptrtoint ptr %flexfat.base to i64
; CHECK: %v = load i8, ptr %q
  %frozen = freeze ptr %p
  %q = getelementptr i8, ptr %frozen, i64 1
  %v = load i8, ptr %q
  ret i8 %v
}

define i8 @addrspacecast(ptr %p) {
; CHECK-LABEL: @addrspacecast(
; CHECK: %flexfat.base = inttoptr
; CHECK: %as = addrspacecast ptr %p to ptr addrspace(1)
; CHECK: %flexfat.base.cast = addrspacecast ptr %flexfat.base to ptr addrspace(1)
; CHECK: ptrtoint ptr addrspace(1) %as to i64
; CHECK: ptrtoint ptr addrspace(1) %flexfat.base.cast to i64
; CHECK: %v = load i8, ptr addrspace(1) %as
  %as = addrspacecast ptr %p to ptr addrspace(1)
  %v = load i8, ptr addrspace(1) %as
  ret i8 %v
}

define i8 @select_different_roots(i1 %choose, ptr %a, ptr %b) {
; CHECK-LABEL: @select_different_roots(
; CHECK: %p = select i1 %choose, ptr %a, ptr %b
; CHECK-NEXT: %flexfat.root.int = ptrtoint ptr %p to i64, !nosanitize
; CHECK-NEXT: %flexfat.region.raw = lshr i64 %flexfat.root.int, {{32|38}}, !nosanitize
; CHECK-NEXT: %flexfat.address.valid = icmp ult i64 %flexfat.root.int, 281474976710656, !nosanitize
; CHECK-NEXT: %flexfat.region = select i1 %flexfat.address.valid, i64 %flexfat.region.raw, i64 0, !nosanitize
; CHECK-NOT: ptrtoint ptr %a
; CHECK-NOT: ptrtoint ptr %b
  %p = select i1 %choose, ptr %a, ptr %b
  %x = load i8, ptr %p
  %q = getelementptr i8, ptr %p, i64 1
  %y = load i8, ptr %q
  %sum = add i8 %x, %y
  ret i8 %sum
}

define i8 @select_same_root(i1 %choose, ptr %root, i64 %a, i64 %b) {
; CHECK-LABEL: @select_same_root(
; CHECK-COUNT-1: %flexfat.root.int = ptrtoint ptr %root to i64
; CHECK: %left = getelementptr i8, ptr %root, i64 %a
; CHECK: %right.raw = getelementptr i8, ptr %root, i64 %b
; CHECK: %right = freeze ptr %right.raw
; CHECK: %p = select i1 %choose, ptr %left, ptr %right
; CHECK-NOT: %flexfat.root.int{{[0-9]*}} = ptrtoint ptr %p
  %left = getelementptr i8, ptr %root, i64 %a
  %right.raw = getelementptr i8, ptr %root, i64 %b
  %right = freeze ptr %right.raw
  %p = select i1 %choose, ptr %left, ptr %right
  %v = load i8, ptr %p
  ret i8 %v
}

define i8 @select_heap_or_global(i1 %choose) {
; CHECK-LABEL: @select_heap_or_global(
; CHECK: %heap = call ptr @malloc(i64 16)
; CHECK-NEXT: %p = select i1 %choose, ptr %heap, ptr @global_byte
; CHECK-NEXT: %flexfat.root.int = ptrtoint ptr %p to i64
; CHECK-NOT: ptrtoint ptr %heap
; CHECK: %v = load i8, ptr %p
  %heap = call ptr @malloc(i64 16)
  %p = select i1 %choose, ptr %heap, ptr @global_byte
  %v = load i8, ptr %p
  ret i8 %v
}

define i8 @select_inactive_invalid_pointer(i1 %is_long, ptr %long_data, i64 %short_bits) {
; CHECK-LABEL: @select_inactive_invalid_pointer(
; CHECK: %inactive = inttoptr i64 %tagged to ptr
; CHECK-NEXT: %selected = select i1 %is_long, ptr %long_data, ptr %inactive
; CHECK-NEXT: %flexfat.root.int = ptrtoint ptr %selected to i64, !nosanitize
; CHECK-NOT: ptrtoint ptr %inactive
; CHECK: %flexfat.address.valid = icmp ult i64 %flexfat.root.int, 281474976710656
; CHECK: select i1 %flexfat.address.valid, i64 %flexfat.region.raw, i64 0
  %tagged = or i64 %short_bits, -281474976710656
  %inactive = inttoptr i64 %tagged to ptr
  %selected = select i1 %is_long, ptr %long_data, ptr %inactive
  %v = load i8, ptr %selected
  ret i8 %v
}

define i8 @loop_phi(ptr %seed, i1 %again) {
; CHECK-LABEL: @loop_phi(
; CHECK-COUNT-1: %flexfat.root.int = ptrtoint ptr %seed to i64
; CHECK: %flexfat.base = phi ptr [ %flexfat.base{{[0-9]+}}, %entry ], [ %flexfat.base, %{{[0-9A-Za-z_.]+}} ]
; CHECK-NOT: %flexfat.root.int{{[0-9]*}} = ptrtoint ptr %seed to i64
entry:
  br label %loop
loop:
  %p = phi ptr [ %seed, %entry ], [ %next, %loop ]
  %x = load i8, ptr %p
  %next = getelementptr i8, ptr %p, i64 1
  br i1 %again, label %loop, label %exit
exit:
  ret i8 %x
}

define i8 @nested_loop_phi(ptr %seed, i1 %outer_again, i1 %inner_again) {
; CHECK-LABEL: @nested_loop_phi(
; CHECK: %flexfat.base1 = phi ptr [ %flexfat.base{{[0-9]+}}, %entry ], [ %flexfat.base, %outer.latch ]
; CHECK: %flexfat.base = phi ptr [ %flexfat.base1, %outer ], [ %flexfat.base, %{{[0-9A-Za-z_.]+}} ]
entry:
  br label %outer
outer:
  %outer.p = phi ptr [ %seed, %entry ], [ %outer.next, %outer.latch ]
  br label %inner
inner:
  %inner.p = phi ptr [ %outer.p, %outer ], [ %inner.next, %inner ]
  %v = load i8, ptr %inner.p
  %inner.next = getelementptr i8, ptr %inner.p, i64 1
  br i1 %inner_again, label %inner, label %outer.latch
outer.latch:
  %outer.next = getelementptr i8, ptr %inner.p, i64 1
  br i1 %outer_again, label %outer, label %exit
exit:
  ret i8 %v
}

define i8 @ordinary_malloc(i64 %offset) {
; CHECK-LABEL: @ordinary_malloc(
; CHECK: %p = call ptr @malloc(i64 64)
; CHECK-NEXT: %q = getelementptr i8, ptr %p, i64 %offset
; CHECK-NOT: %flexfat.root.int = ptrtoint ptr %p
; CHECK: ptrtoint ptr %p to i64
; CHECK: icmp ult i64 {{.*}}, 281474976710656
  %p = call ptr @malloc(i64 64)
  %q = getelementptr i8, ptr %p, i64 %offset
  %value = load i8, ptr %q
  ret i8 %value
}

define i8 @ordinary_families(i64 %offset, ptr %old, ptr %source) {
; CHECK-LABEL: @ordinary_families(
; CHECK: %calloc = call ptr @calloc(i64 4, i64 16)
; CHECK: %realloc = call ptr @realloc(ptr %old, i64 64)
; CHECK: %duplicate = call ptr @strdup(ptr %source)
; CHECK: %new = call ptr @_Znwm(i64 64)
; CHECK: %selected = select i1
; CHECK-NOT: %flexfat.root.int = ptrtoint ptr %calloc
; CHECK-NOT: %flexfat.root.int{{[0-9]*}} = ptrtoint ptr %realloc
; CHECK-NOT: %flexfat.root.int{{[0-9]*}} = ptrtoint ptr %duplicate
; CHECK-NOT: %flexfat.root.int{{[0-9]*}} = ptrtoint ptr %new
  %calloc = call ptr @calloc(i64 4, i64 16)
  %realloc = call ptr @realloc(ptr %old, i64 64)
  %duplicate = call ptr @strdup(ptr %source)
  %new = call ptr @_Znwm(i64 64)
  %pick0 = icmp eq ptr %old, null
  %pick1 = icmp eq ptr %source, null
  %left = select i1 %pick0, ptr %calloc, ptr %realloc
  %right = select i1 %pick1, ptr %duplicate, ptr %new
  %selected = select i1 %pick0, ptr %left, ptr %right
  %q = getelementptr i8, ptr %selected, i64 %offset
  %value = load i8, ptr %q
  ret i8 %value
}

define i8 @aligned_families(i64 %offset) {
; CHECK-LABEL: @aligned_families(
; CHECK: %c = call ptr @aligned_alloc(i64 64, i64 128)
; CHECK-NEXT: %flexfat.root.int = ptrtoint ptr %c to i64
; CHECK: %cpp = call ptr @_ZnwmSt11align_val_t(i64 128, i64 64)
; CHECK-NEXT: %flexfat.root.int{{[0-9]*}} = ptrtoint ptr %cpp to i64
  %c = call ptr @aligned_alloc(i64 64, i64 128)
  %cq = getelementptr i8, ptr %c, i64 %offset
  %cv = load i8, ptr %cq
  %cpp = call ptr @_ZnwmSt11align_val_t(i64 128, i64 64)
  %cppq = getelementptr i8, ptr %cpp, i64 %offset
  %cppv = load i8, ptr %cppq
  %sum = add i8 %cv, %cppv
  ret i8 %sum
}

define ptr @musttail_aligned_alloc(i64 %alignment, i64 %size) {
; CHECK-LABEL: @musttail_aligned_alloc(
; CHECK: %p = musttail call ptr @aligned_alloc(i64 %alignment, i64 %size)
; CHECK-NEXT: ret ptr %p
  %p = musttail call ptr @aligned_alloc(i64 %alignment, i64 %size)
  ret ptr %p
}

define i8 @unknown_result(i64 %offset) {
; CHECK-LABEL: @unknown_result(
; CHECK: %p = call ptr @unknown_pointer()
; CHECK-NEXT: %flexfat.root.int = ptrtoint ptr %p to i64
  %p = call ptr @unknown_pointer()
  %q = getelementptr i8, ptr %p, i64 %offset
  %value = load i8, ptr %q
  ret i8 %value
}

define i8 @allocation_phi(i1 %choose, i64 %offset) {
; CHECK-LABEL: @allocation_phi(
; CHECK: %a = call ptr @malloc(i64 64)
; CHECK-NEXT: br label %merge
; CHECK: %b = call ptr @calloc(i64 1, i64 64)
; CHECK-NEXT: br label %merge
; CHECK: %root = phi ptr
; CHECK-NEXT: %flexfat.base = phi ptr [ %a, %left ], [ %b, %right ]
; CHECK-NOT: %flexfat.root.int = ptrtoint ptr %a
; CHECK-NOT: %flexfat.root.int{{[0-9]*}} = ptrtoint ptr %b
entry:
  br i1 %choose, label %left, label %right
left:
  %a = call ptr @malloc(i64 64)
  br label %merge
right:
  %b = call ptr @calloc(i64 1, i64 64)
  br label %merge
merge:
  %root = phi ptr [ %a, %left ], [ %b, %right ]
  %q = getelementptr i8, ptr %root, i64 %offset
  %value = load i8, ptr %q
  ret i8 %value
}

define i8 @ordinary_invoke(i64 %offset) personality ptr @__gxx_personality_v0 {
; CHECK-LABEL: @ordinary_invoke(
; CHECK: %p = invoke ptr @malloc(i64 64)
; CHECK-NEXT: to label %normal unwind label %exception
; CHECK: normal:
; CHECK-NEXT: %q = getelementptr i8, ptr %p, i64 %offset
entry:
  %p = invoke ptr @malloc(i64 64) to label %normal unwind label %exception
normal:
  %q = getelementptr i8, ptr %p, i64 %offset
  %value = load i8, ptr %q
  ret i8 %value
exception:
  %landing = landingpad { ptr, i32 } cleanup
  ret i8 0
}

define i8 @aligned_invoke(i64 %offset) personality ptr @__gxx_personality_v0 {
; CHECK-LABEL: @aligned_invoke(
; CHECK: %p = invoke ptr @aligned_alloc(i64 64, i64 128)
; CHECK: to label %normal.split unwind label %exception
; CHECK: normal.split:
; CHECK-NEXT: %flexfat.root.int = ptrtoint ptr %p to i64
entry:
  %p = invoke ptr @aligned_alloc(i64 64, i64 128)
      to label %normal unwind label %exception
normal:
  %q = getelementptr i8, ptr %p, i64 %offset
  %value = load i8, ptr %q
  ret i8 %value
exception:
  %landing = landingpad { ptr, i32 } cleanup
  ret i8 0
}

define i8 @invoke_phi_root(i1 %choose, ptr %fallback)
    personality ptr @__gxx_personality_v0 {
; CHECK-LABEL: @invoke_phi_root(
; CHECK: %p = invoke ptr @unknown_pointer()
; CHECK: to label %{{[0-9A-Za-z_.]+}} unwind label %exception
; CHECK: %root = phi ptr
; CHECK-NEXT: %flexfat.base = phi ptr
; CHECK: %v = load i8, ptr %root
entry:
  br i1 %choose, label %invoke.block, label %other

invoke.block:
  %p = invoke ptr @unknown_pointer() to label %merge unwind label %exception

other:
  br label %merge

merge:
  %root = phi ptr [ %p, %invoke.block ], [ %fallback, %other ]
  %v = load i8, ptr %root
  ret i8 %v

exception:
  %landing = landingpad { ptr, i32 } cleanup
  ret i8 0
}

define i8 @foreign_constant() {
; CHECK-LABEL: @foreign_constant(
; CHECK: load i64, ptr inttoptr (i64 {{[0-9]+}} to ptr)
; CHECK: load i8, ptr inttoptr (i64 4096 to ptr)
  %v = load i8, ptr inttoptr (i64 4096 to ptr)
  ret i8 %v
}

define i64 @managed_constant() {
; CHECK-LABEL: @managed_constant(
; CHECK-NOT: load i64
; CHECK: icmp uge i64 {{.*}}, 15, !nosanitize
; CHECK: call void @__flexfat_report_oob
; CHECK: load i64, ptr inttoptr (i64 17592186044428 to ptr)
  %v = load i64, ptr inttoptr (i64 17592186044428 to ptr)
  ret i64 %v
}

define i8 @noncanonical_constant() {
; CHECK-LABEL: @noncanonical_constant(
; CHECK: load i64, ptr inttoptr (i64 {{[0-9]+}} to ptr)
; CHECK: call void @__flexfat_report_oob
; CHECK: load i8, ptr inttoptr (i64 -281474976710655 to ptr)
  %v = load i8, ptr inttoptr (i64 -281474976710655 to ptr)
  ret i8 %v
}

define i8 @reloaded_spill() {
; CHECK-LABEL: @reloaded_spill(
; CHECK: %allocated = call ptr @malloc(i64 16)
; CHECK: store ptr %allocated, ptr %slot
; CHECK: %loaded = load ptr, ptr %slot
; CHECK: ptrtoint ptr %loaded to i64
; CHECK: %value = load i8, ptr %loaded
entry:
  %slot = alloca ptr
  %allocated = call ptr @malloc(i64 16)
  store ptr %allocated, ptr %slot
  %loaded = load ptr, ptr %slot
  %value = load i8, ptr %loaded
  ret i8 %value
}
