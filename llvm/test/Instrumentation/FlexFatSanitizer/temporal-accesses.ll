; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s
; RUN: opt -passes='flexfat<tbi=prior-byte>,verify' -S %s | FileCheck %s
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow>,verify' -S %s | FileCheck %s %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow>,verify' -S %s | FileCheck %s %}
; Right-align mode emits the same checks with another reporter.
; RUN: opt -passes='flexfat<tbi=last-byte;right-align>,verify' -S %s | sed 's/_report_oob_right_align/_report_oob/' | FileCheck %s
; RUN: opt -passes='flexfat<tbi=prior-byte;right-align>,verify' -S %s | sed 's/_report_oob_right_align/_report_oob/' | FileCheck %s
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow;right-align>,verify' -S %s | sed 's/_report_oob_right_align/_report_oob/' | FileCheck %s %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow;right-align>,verify' -S %s | sed 's/_report_oob_right_align/_report_oob/' | FileCheck %s %}

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

@global = global i8 0

declare ptr @malloc(i64)
declare void @may_free(ptr)
declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)
declare void @llvm.memmove.p0.p0.i64(ptr, ptr, i64, i1)
declare void @llvm.memset.p0.i64(ptr, i8, i64, i1)

define i32 @load(ptr %p) {
; CHECK-LABEL: @load(
; CHECK: [[TAGGED:%.*]] = ptrtoint ptr %p to i64
; CHECK: [[RAW:%.*]] = and i64 [[TAGGED]], 72057594037927935
; CHECK: call void @__flexfat_report_oob
; CHECK: [[GENERATION:%flexfat.generation]] = load i8, ptr %flexfat.metadata
; CHECK: [[TAG:%.*]] = lshr i64 [[TAGGED]], 56
; CHECK: icmp eq i8 {{.*}}, [[GENERATION]]
; CHECK: br i1
; CHECK: [[OBSERVED:%.*]] = zext i8 [[GENERATION]] to i32
; CHECK: call void @__flexfat_report_temporal_v3(i64 [[TAGGED]], i64 4, i32 0, i32 [[OBSERVED]])
; CHECK-NEXT: unreachable
; CHECK: load i32, ptr %p
  %v = load i32, ptr %p
  ret i32 %v
}

define void @store(ptr %p, i32 %v) {
; CHECK-LABEL: @store(
; CHECK: call void @__flexfat_report_temporal_v3(i64 {{.*}}, i64 4, i32 1, i32 {{.*}})
; CHECK: store i32 %v, ptr %p
  store i32 %v, ptr %p
  ret void
}

define i32 @atomicrmw(ptr %p) {
; CHECK-LABEL: @atomicrmw(
; CHECK: call void @__flexfat_report_temporal_v3(i64 {{.*}}, i64 4, i32 1, i32 {{.*}})
; CHECK: atomicrmw
  %v = atomicrmw add ptr %p, i32 1 seq_cst
  ret i32 %v
}

define { i32, i1 } @cmpxchg(ptr %p) {
; CHECK-LABEL: @cmpxchg(
; CHECK: call void @__flexfat_report_temporal_v3(i64 {{.*}}, i64 4, i32 1, i32 {{.*}})
; CHECK: cmpxchg
  %v = cmpxchg ptr %p, i32 1, i32 2 seq_cst seq_cst
  ret { i32, i1 } %v
}

define <4 x i32> @vector_load(ptr %p) {
; CHECK-LABEL: @vector_load(
; CHECK: call void @__flexfat_report_temporal_v3(i64 {{.*}}, i64 16, i32 0, i32 {{.*}})
; CHECK: load <4 x i32>
  %v = load <4 x i32>, ptr %p
  ret <4 x i32> %v
}

define <vscale x 4 x i32> @scalable_load(ptr %p) {
; CHECK-LABEL: @scalable_load(
; CHECK: [[VSCALE:%.*]] = call i64 @llvm.vscale.i64()
; CHECK: [[SIZE:%.*]] = mul nuw i64 [[VSCALE]], 16
; CHECK: call void @__flexfat_report_temporal_v3(i64 {{.*}}, i64 [[SIZE]], i32 0, i32 {{.*}})
; CHECK: load <vscale x 4 x i32>
  %v = load <vscale x 4 x i32>, ptr %p
  ret <vscale x 4 x i32> %v
}

define void @memcpy(ptr %dst, ptr %src, i64 %n) {
; CHECK-LABEL: @memcpy(
; CHECK: [[NONZERO:%.*]] = icmp ne i64 %n, 0
; CHECK: br i1 [[NONZERO]]
; CHECK: call void @__flexfat_report_temporal_v3(i64 {{.*}}, i64 %n, i32 1, i32 {{.*}})
; CHECK: call void @__flexfat_report_temporal_v3(i64 {{.*}}, i64 %n, i32 0, i32 {{.*}})
; CHECK: call void @llvm.memcpy
  call void @llvm.memcpy.p0.p0.i64(ptr %dst, ptr %src, i64 %n, i1 false)
  ret void
}

define void @memmove(ptr %dst, ptr %src, i64 %n) {
; CHECK-LABEL: @memmove(
; CHECK: call void @__flexfat_report_temporal_v3(i64 {{.*}}, i64 %n, i32 1, i32 {{.*}})
; CHECK: call void @__flexfat_report_temporal_v3(i64 {{.*}}, i64 %n, i32 0, i32 {{.*}})
; CHECK: call void @llvm.memmove
  call void @llvm.memmove.p0.p0.i64(ptr %dst, ptr %src, i64 %n, i1 false)
  ret void
}

define void @memset(ptr %dst, i64 %n) {
; CHECK-LABEL: @memset(
; CHECK: call void @__flexfat_report_temporal_v3(i64 {{.*}}, i64 %n, i32 1, i32 {{.*}})
; CHECK: call void @llvm.memset
  call void @llvm.memset.p0.i64(ptr %dst, i8 0, i64 %n, i1 false)
  ret void
}

define void @empty_memset(ptr %dst) {
; CHECK-LABEL: @empty_memset(
; CHECK-NOT: call void @__flexfat_report_temporal_v3
; CHECK: ret void
  call void @llvm.memset.p0.i64(ptr %dst, i8 0, i64 0, i1 false)
  ret void
}

define i32 @fresh_allocation() {
; CHECK-LABEL: @fresh_allocation(
; CHECK: call void @__flexfat_report_temporal_v3(i64 {{.*}}, i64 4, i32 1, i32 {{.*}})
; CHECK: store i32 7, ptr %p
; CHECK: call void @may_free
; CHECK: call void @__flexfat_report_temporal_v3(i64 {{.*}}, i64 4, i32 0, i32 {{.*}})
; CHECK: load i32, ptr %p
  %p = call ptr @malloc(i64 16)
  store i32 7, ptr %p
  call void @may_free(ptr %p)
  %v = load i32, ptr %p
  ret i32 %v
}

define ptr @escape(ptr %p, i64 %n) {
; CHECK-LABEL: @escape(
; CHECK: call void @__flexfat_report_oob
; CHECK-NOT: load i8
; CHECK-NOT: call void @__flexfat_report_temporal_v3
; CHECK: ret ptr %q
  %q = getelementptr i8, ptr %p, i64 %n
  ret ptr %q
}

define i8 @stack_and_global(<vscale x 4 x i32> %vector) {
; CHECK-LABEL: @stack_and_global(
; CHECK-NOT: call void @__flexfat_report_temporal_v3
; CHECK: ret i8
  %stack = alloca <vscale x 4 x i32>
  store <vscale x 4 x i32> %vector, ptr %stack
  %v = load i8, ptr @global
  ret i8 %v
}
