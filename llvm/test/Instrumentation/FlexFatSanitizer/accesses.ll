; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s --check-prefixes=CHECK,POINT
; RUN: opt -passes='flexfat<whole-access>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,WHOLE
; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,POINT
; RUN: opt -passes='flexfat<tbi=prior-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,POINT
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,POINT %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,POINT %}
; Right-align mode emits the same checks with another reporter.
; RUN: opt -passes='flexfat<right-align>,verify' -S %s | sed 's/_report_oob_right_align/_report_oob/' | FileCheck %s --check-prefixes=CHECK,POINT
; RUN: opt -passes='flexfat<whole-access;right-align>,verify' -S %s | sed 's/_report_oob_right_align/_report_oob/' | FileCheck %s --check-prefixes=CHECK,WHOLE
; RUN: opt -passes='flexfat<tbi=last-byte;right-align>,verify' -S %s | sed 's/_report_oob_right_align/_report_oob/' | FileCheck %s --check-prefixes=CHECK,POINT
; RUN: opt -passes='flexfat<tbi=prior-byte;right-align>,verify' -S %s | sed 's/_report_oob_right_align/_report_oob/' | FileCheck %s --check-prefixes=CHECK,POINT
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow;right-align>,verify' -S %s | sed 's/_report_oob_right_align/_report_oob/' | FileCheck %s --check-prefixes=CHECK,POINT %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow;right-align>,verify' -S %s | sed 's/_report_oob_right_align/_report_oob/' | FileCheck %s --check-prefixes=CHECK,POINT %}

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

@global = global i8 0

declare ptr @malloc(i64)
declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)
declare void @llvm.memmove.p0.p0.i64(ptr, ptr, i64, i1)
declare void @llvm.memset.p0.i64(ptr, i8, i64, i1)

define i32 @load(ptr %p) {
; CHECK-LABEL: @load(
; POINT: icmp uge i64 {{%[0-9]+}}, [[BOUND:%.*]], !nosanitize
; WHOLE: icmp ugt i64 4, [[BOUND:%.*]], !nosanitize
; CHECK: br i1
; CHECK: call void @__flexfat_report_oob({{.*}}, i64 [[BOUND]], i32 0)
; CHECK-NEXT: unreachable
; CHECK: load i32, ptr %p
  %v = load i32, ptr %p
  ret i32 %v
}

define void @store(ptr %p, i32 %v) {
; CHECK-LABEL: @store(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i32 %v, ptr %p
  store i32 %v, ptr %p
  ret void
}

define i32 @volatile_load(ptr %p) {
; CHECK-LABEL: @volatile_load(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load volatile i32, ptr %p
  %v = load volatile i32, ptr %p
  ret i32 %v
}

define i32 @atomicrmw(ptr %p) {
; CHECK-LABEL: @atomicrmw(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: atomicrmw add ptr %p
  %v = atomicrmw add ptr %p, i32 1 monotonic
  ret i32 %v
}

define { i32, i1 } @cmpxchg(ptr %p) {
; CHECK-LABEL: @cmpxchg(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: cmpxchg ptr %p
  %v = cmpxchg ptr %p, i32 0, i32 1 monotonic monotonic
  ret { i32, i1 } %v
}

define <4 x i32> @vector_load(ptr %p) {
; CHECK-LABEL: @vector_load(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load <4 x i32>, ptr %p
  %v = load <4 x i32>, ptr %p
  ret <4 x i32> %v
}

define <vscale x 4 x i32> @scalable_load(ptr %p) {
; CHECK-LABEL: @scalable_load(
; CHECK: call i64 @llvm.vscale.i64()
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load <vscale x 4 x i32>, ptr %p
  %v = load <vscale x 4 x i32>, ptr %p
  ret <vscale x 4 x i32> %v
}

define void @memcpy(ptr %dst, ptr %src, i64 %n) {
; CHECK-LABEL: @memcpy(
; CHECK: icmp ne i64 %n, 0
; CHECK: icmp ugt i64 %n,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: icmp ugt i64 %n,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: call void @llvm.memcpy
  call void @llvm.memcpy.p0.p0.i64(ptr %dst, ptr %src, i64 %n, i1 false)
  ret void
}

define void @memmove(ptr %dst, ptr %src, i64 %n) {
; CHECK-LABEL: @memmove(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: call void @llvm.memmove
  call void @llvm.memmove.p0.p0.i64(ptr %dst, ptr %src, i64 %n, i1 false)
  ret void
}

define void @memset(ptr %dst, i64 %n) {
; CHECK-LABEL: @memset(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: call void @llvm.memset
  call void @llvm.memset.p0.i64(ptr %dst, i8 0, i64 %n, i1 false)
  ret void
}

define void @empty_memset(ptr %dst) {
; CHECK-LABEL: @empty_memset(
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: ret void
  call void @llvm.memset.p0.i64(ptr %dst, i8 0, i64 0, i1 false)
  ret void
}

define i8 @one_past_end() {
; CHECK-LABEL: @one_past_end(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load volatile i8, ptr %end
  %p = call ptr @malloc(i64 16)
  %end = getelementptr i8, ptr %p, i64 16
  %v = load volatile i8, ptr %end
  ret i8 %v
}

define i8 @stack_and_global() {
; CHECK-LABEL: @stack_and_global(
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: ret i8
  %stack = alloca [4 x i8]
  %element = getelementptr i8, ptr %stack, i64 1
  %a = load i8, ptr %element
  %b = load i8, ptr @global
  %sum = add i8 %a, %b
  ret i8 %sum
}

define i32 @nosanitize(ptr %p) {
; CHECK-LABEL: @nosanitize(
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: ret i32
  %v = load i32, ptr %p, !nosanitize !0
  ret i32 %v
}

define void @__flexfat_internal(ptr %p) {
; CHECK-LABEL: @__flexfat_internal(
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: ret void
  store i32 0, ptr %p
  ret void
}

!0 = !{}
