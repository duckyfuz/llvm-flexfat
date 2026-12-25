; RUN: opt -passes='flexfat<right-align>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,OFF,%if flexfat-custom-config %{CUSTOM%} %else %{POW2%} --implicit-check-not='@__flexfat_report_oob(' --implicit-check-not=__flexfat_tbi --implicit-check-not=llvm.global_ctors
; RUN: opt -passes='flexfat<whole-access;right-align>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,OFF --implicit-check-not='@__flexfat_report_oob('
; RUN: opt -passes='flexfat<tbi=last-byte;right-align>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,TBI,LAST --implicit-check-not='@__flexfat_report_oob('
; RUN: opt -passes='flexfat<right-align;tbi=prior-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,TBI,PRIOR --implicit-check-not='@__flexfat_report_oob('
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow;right-align>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,TBI,SHADOW --implicit-check-not='@__flexfat_report_oob(' %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow;right-align>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,TBI,PACKED --implicit-check-not='@__flexfat_report_oob(' %}

; Without the option the allocation result is the base, and the reporter is the
; default one.
; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s --check-prefix=DEFAULT --implicit-check-not=right_align

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

declare ptr @malloc(i64)
declare ptr @calloc(i64, i64)
declare ptr @realloc(ptr, i64)
declare ptr @strdup(ptr)
declare ptr @strndup(ptr, i64)
declare ptr @_Znwm(i64)
declare ptr @_Znam(i64)
declare ptr @_ZnwmRKSt9nothrow_t(i64, ptr)
declare ptr @_ZnamRKSt9nothrow_t(i64, ptr)
declare ptr @_Znwj(i32)
declare ptr @_Znaj(i32)
declare ptr @_ZnwjRKSt9nothrow_t(i32, ptr)
declare ptr @_ZnajRKSt9nothrow_t(i32, ptr)
declare ptr @aligned_alloc(i64, i64)
declare void @sink(ptr)
declare i32 @__gxx_personality_v0(...)

define i8 @malloc_result(i64 %offset) {
; CHECK-LABEL: @malloc_result(
; CHECK: %p = call ptr @malloc(i64 64)
; CHECK-NEXT: %flexfat.root.int = ptrtoint ptr %p to i64
; POW2: %flexfat.base.int = and i64 %flexfat.root.int, %flexfat.mask
; CUSTOM: %flexfat.base.int = mul i64 %flexfat.slot,
; CHECK: %flexfat.base = inttoptr i64 %flexfat.base.int to ptr
; CHECK: %q = getelementptr i8, ptr %p, i64 %offset
; OFF: [[POINTER:%.*]] = ptrtoint ptr %q to i64
; OFF-NEXT: [[BASE:%.*]] = ptrtoint ptr %flexfat.base to i64
; TBI: [[TAGGED:%.*]] = ptrtoint ptr %q to i64
; TBI-NEXT: [[POINTER:%.*]] = and i64 [[TAGGED]], 72057594037927935
; TBI-NEXT: [[TAGGED_BASE:%.*]] = ptrtoint ptr %flexfat.base to i64
; TBI-NEXT: [[BASE:%.*]] = and i64 [[TAGGED_BASE]], 72057594037927935
; CHECK: sub i64 [[POINTER]], [[BASE]]
; CHECK: call void @__flexfat_report_oob_right_align(i64 [[POINTER]], i64 [[BASE]], i64 {{.*}}, i32 0)
; CHECK-NEXT: unreachable
; TBI: %flexfat.generation = load i8, ptr %flexfat.metadata
; CHECK: %value = load i8, ptr %q
; DEFAULT-LABEL: @malloc_result(
; DEFAULT: %p = call ptr @malloc(i64 64)
; DEFAULT-NEXT: %q = getelementptr i8, ptr %p, i64 %offset
; DEFAULT-NEXT: [[POINTER:%.*]] = ptrtoint ptr %q to i64
; DEFAULT-NEXT: [[BASE:%.*]] = ptrtoint ptr %p to i64
; DEFAULT: call void @__flexfat_report_oob(i64 [[POINTER]], i64 [[BASE]], i64 {{.*}}, i32 0)
  %p = call ptr @malloc(i64 64)
  %q = getelementptr i8, ptr %p, i64 %offset
  %value = load i8, ptr %q
  ret i8 %value
}

define void @families(i64 %offset, ptr %source, ptr %nothrow) {
; CHECK-LABEL: @families(
; CHECK: %calloc = call ptr @calloc(
; CHECK-NEXT: ptrtoint ptr %calloc to i64
; CHECK: %realloc = call ptr @realloc(
; CHECK-NEXT: ptrtoint ptr %realloc to i64
; CHECK: %strdup = call ptr @strdup(
; CHECK-NEXT: ptrtoint ptr %strdup to i64
; CHECK: %strndup = call ptr @strndup(
; CHECK-NEXT: ptrtoint ptr %strndup to i64
; CHECK: %new = call ptr @_Znwm(
; CHECK-NEXT: ptrtoint ptr %new to i64
; CHECK: %new.array = call ptr @_Znam(
; CHECK-NEXT: ptrtoint ptr %new.array to i64
; CHECK: %new.nothrow = call ptr @_ZnwmRKSt9nothrow_t(
; CHECK-NEXT: ptrtoint ptr %new.nothrow to i64
; CHECK: %new.array.nothrow = call ptr @_ZnamRKSt9nothrow_t(
; CHECK-NEXT: ptrtoint ptr %new.array.nothrow to i64
; CHECK: %new32 = call ptr @_Znwj(
; CHECK-NEXT: ptrtoint ptr %new32 to i64
; CHECK: %new32.array = call ptr @_Znaj(
; CHECK-NEXT: ptrtoint ptr %new32.array to i64
; CHECK: %new32.nothrow = call ptr @_ZnwjRKSt9nothrow_t(
; CHECK-NEXT: ptrtoint ptr %new32.nothrow to i64
; CHECK: %new32.array.nothrow = call ptr @_ZnajRKSt9nothrow_t(
; CHECK-NEXT: ptrtoint ptr %new32.array.nothrow to i64
; CHECK: %aligned = call ptr @aligned_alloc(
; CHECK-NEXT: ptrtoint ptr %aligned to i64
; CHECK: ret void
  %calloc = call ptr @calloc(i64 4, i64 16)
  %calloc.q = getelementptr i8, ptr %calloc, i64 %offset
  store i8 0, ptr %calloc.q
  %realloc = call ptr @realloc(ptr null, i64 64)
  %realloc.q = getelementptr i8, ptr %realloc, i64 %offset
  store i8 0, ptr %realloc.q
  %strdup = call ptr @strdup(ptr %source)
  %strdup.q = getelementptr i8, ptr %strdup, i64 %offset
  store i8 0, ptr %strdup.q
  %strndup = call ptr @strndup(ptr %source, i64 8)
  %strndup.q = getelementptr i8, ptr %strndup, i64 %offset
  store i8 0, ptr %strndup.q
  %new = call ptr @_Znwm(i64 64)
  %new.q = getelementptr i8, ptr %new, i64 %offset
  store i8 0, ptr %new.q
  %new.array = call ptr @_Znam(i64 64)
  %new.array.q = getelementptr i8, ptr %new.array, i64 %offset
  store i8 0, ptr %new.array.q
  %new.nothrow = call ptr @_ZnwmRKSt9nothrow_t(i64 64, ptr %nothrow)
  %new.nothrow.q = getelementptr i8, ptr %new.nothrow, i64 %offset
  store i8 0, ptr %new.nothrow.q
  %new.array.nothrow = call ptr @_ZnamRKSt9nothrow_t(i64 64, ptr %nothrow)
  %new.array.nothrow.q = getelementptr i8, ptr %new.array.nothrow, i64 %offset
  store i8 0, ptr %new.array.nothrow.q
  %new32 = call ptr @_Znwj(i32 64)
  %new32.q = getelementptr i8, ptr %new32, i64 %offset
  store i8 0, ptr %new32.q
  %new32.array = call ptr @_Znaj(i32 64)
  %new32.array.q = getelementptr i8, ptr %new32.array, i64 %offset
  store i8 0, ptr %new32.array.q
  %new32.nothrow = call ptr @_ZnwjRKSt9nothrow_t(i32 64, ptr %nothrow)
  %new32.nothrow.q = getelementptr i8, ptr %new32.nothrow, i64 %offset
  store i8 0, ptr %new32.nothrow.q
  %new32.array.nothrow = call ptr @_ZnajRKSt9nothrow_t(i32 64, ptr %nothrow)
  %new32.array.nothrow.q = getelementptr i8, ptr %new32.array.nothrow, i64 %offset
  store i8 0, ptr %new32.array.nothrow.q
  %aligned = call ptr @aligned_alloc(i64 64, i64 128)
  %aligned.q = getelementptr i8, ptr %aligned, i64 %offset
  store i8 0, ptr %aligned.q
  ret void
}

define i8 @allocation_phi(i1 %choose, i64 %offset) {
; CHECK-LABEL: @allocation_phi(
; CHECK: %a = call ptr @malloc(i64 64)
; CHECK-NEXT: ptrtoint ptr %a to i64
; CHECK: [[A:%flexfat.base[0-9]*]] = inttoptr
; CHECK: %b = call ptr @calloc(i64 1, i64 64)
; CHECK-NEXT: ptrtoint ptr %b to i64
; CHECK: [[B:%flexfat.base[0-9]*]] = inttoptr
; CHECK: %root = phi ptr
; CHECK-NEXT: %flexfat.base{{[0-9]*}} = phi ptr [ [[A]], %left ], [ [[B]], %right ]
; CHECK-NEXT: %flexfat.size{{[0-9]*}} = phi i64
; CHECK: call void @__flexfat_report_oob_right_align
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

define i8 @select_same_root(i1 %choose, i64 %offset) {
; CHECK-LABEL: @select_same_root(
; CHECK: %root = call ptr @malloc(i64 64)
; CHECK-NEXT: ptrtoint ptr %root to i64
; CHECK: %p = select i1 %choose, ptr %root, ptr %q
; CHECK-NEXT: ptrtoint ptr %p to i64
; CHECK: ptrtoint ptr %flexfat.base to i64
; CHECK: call void @__flexfat_report_oob_right_align
  %root = call ptr @malloc(i64 64)
  %q = getelementptr i8, ptr %root, i64 %offset
  %p = select i1 %choose, ptr %root, ptr %q
  %value = load i8, ptr %p
  ret i8 %value
}

define i8 @addrspacecast(i64 %offset) {
; CHECK-LABEL: @addrspacecast(
; CHECK: %p = call ptr @malloc(i64 64)
; CHECK-NEXT: ptrtoint ptr %p to i64
; CHECK: %flexfat.base.cast = addrspacecast ptr %flexfat.base to ptr addrspace(1)
; CHECK: call void @__flexfat_report_oob_right_align
  %p = call ptr @malloc(i64 64)
  %as = addrspacecast ptr %p to ptr addrspace(1)
  %q = getelementptr i8, ptr addrspace(1) %as, i64 %offset
  %value = load i8, ptr addrspace(1) %q
  ret i8 %value
}

define i8 @invoke(i64 %offset) personality ptr @__gxx_personality_v0 {
; CHECK-LABEL: @invoke(
; CHECK: %p = invoke ptr @_Znwm(i64 64)
; CHECK-NEXT: to label %normal.split unwind label %exception
; CHECK: normal.split:
; CHECK-NEXT: ptrtoint ptr %p to i64
; CHECK: call void @__flexfat_report_oob_right_align
entry:
  %p = invoke ptr @_Znwm(i64 64) to label %normal unwind label %exception
normal:
  %q = getelementptr i8, ptr %p, i64 %offset
  %value = load i8, ptr %q
  ret i8 %value
exception:
  %landing = landingpad { ptr, i32 } cleanup
  ret i8 0
}

; Nothing may be inserted between a musttail call and its return.
define ptr @musttail(i64 %size) {
; CHECK-LABEL: @musttail(
; CHECK: %p = musttail call ptr @malloc(i64 %size)
; CHECK-NEXT: ret ptr %p
  %p = musttail call ptr @malloc(i64 %size)
  ret ptr %p
}

; The requested size still proves accesses and escapes valid.
define void @static_bounds() {
; CHECK-LABEL: @static_bounds(
; CHECK-NOT: call void @__flexfat_report_oob_right_align
; CHECK: call void @sink(ptr %end)
; CHECK: call void @__flexfat_report_oob_right_align({{.*}}, i32 1)
; CHECK: store volatile i8 1, ptr %end
  %p = call ptr @malloc(i64 17)
  %end = getelementptr i8, ptr %p, i64 17
  call void @sink(ptr %end)
  store volatile i8 1, ptr %end
  ret void
}

; OFF: declare void @__flexfat_report_oob_right_align(i64, i64, i64, i32) #[[ATTRIBUTES:[0-9]+]]
; OFF: attributes #[[ATTRIBUTES]] = { noreturn memory(inaccessiblemem: readwrite) }

; LAST: call void @__flexfat_tbi_abi_last_byte_{{pow2|custom}}_v2()
; PRIOR: call void @__flexfat_tbi_abi_prior_byte_{{pow2|custom}}_v3()
; SHADOW: call void @__flexfat_tbi_abi_v7()
; PACKED: call void @__flexfat_tbi_abi_packed_shadow_pow2_v1()
