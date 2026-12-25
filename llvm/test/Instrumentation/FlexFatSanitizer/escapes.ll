; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s --check-prefixes=CHECK,SPATIAL
; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s --check-prefixes=TBI
; Right-align mode emits the same checks with another reporter.
; RUN: opt -passes='flexfat<right-align>,verify' -S %s | sed 's/_report_oob_right_align/_report_oob/' | FileCheck %s --check-prefixes=CHECK,SPATIAL
; RUN: opt -passes='flexfat<tbi=last-byte;right-align>,verify' -S %s | sed 's/_report_oob_right_align/_report_oob/' | FileCheck %s --check-prefixes=TBI

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

declare ptr @malloc(i64)
declare void @free(ptr)
declare void @sink(ptr)
declare void @sink2(ptr, ptr)

define void @call(i64 %n) {
; CHECK-LABEL: @call(
; CHECK: icmp uge i64
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: call void @sink
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  call void @sink(ptr %q)
  ret void
}

define void @store(ptr %slot, i64 %n) {
; CHECK-LABEL: @store(
; CHECK: call void @__flexfat_report_oob
; CHECK: call void @__flexfat_report_oob
; CHECK: store ptr %q
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  store ptr %q, ptr %slot
  ret void
}

define ptr @return(i64 %n) {
; CHECK-LABEL: @return(
; CHECK: call void @__flexfat_report_oob
; CHECK: ret ptr %q
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  ret ptr %q
}

define i64 @ptrtoint(i64 %n) {
; CHECK-LABEL: @ptrtoint(
; CHECK: call void @__flexfat_report_oob
; CHECK: %bits = ptrtoint ptr %q
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  %bits = ptrtoint ptr %q to i64
  ret i64 %bits
}

define { ptr } @insertvalue(i64 %n) {
; CHECK-LABEL: @insertvalue(
; CHECK: call void @__flexfat_report_oob
; CHECK: insertvalue
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  %aggregate = insertvalue { ptr } poison, ptr %q, 0
  ret { ptr } %aggregate
}

define <2 x ptr> @insertelement(i64 %n) {
; CHECK-LABEL: @insertelement(
; CHECK: call void @__flexfat_report_oob
; CHECK: insertelement
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  %vector = insertelement <2 x ptr> poison, ptr %q, i32 0
  ret <2 x ptr> %vector
}

define void @free_derived(i64 %n) {
; CHECK-LABEL: @free_derived(
; CHECK: call void @__flexfat_report_oob
; CHECK: call void @free
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  call void @free(ptr %q)
  ret void
}

define void @repeated_operand(i64 %n) {
; CHECK-LABEL: @repeated_operand(
; CHECK-COUNT-1: call void @__flexfat_report_oob
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: call void @sink2
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  call void @sink2(ptr %q, ptr %q)
  ret void
}

define void @one_past_end() {
; CHECK-LABEL: @one_past_end(
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: call void @sink
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 16
  call void @sink(ptr %q)
  ret void
}

define void @beyond_one_past_end() {
; CHECK-LABEL: @beyond_one_past_end(
; CHECK: call void @__flexfat_report_oob
; CHECK: call void @sink
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 17
  call void @sink(ptr %q)
  ret void
}

define void @free_allocation() {
; CHECK-LABEL: @free_allocation(
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: call void @free
  %p = call ptr @malloc(i64 16)
  call void @free(ptr %p)
  ret void
}

define i1 @compare_pointers(ptr %p, i64 %n) {
; CHECK-LABEL: @compare_pointers(
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: ret i1
  %end = getelementptr i8, ptr %p, i64 %n
  %same = icmp eq ptr %end, %p
  ret i1 %same
}

define i1 @compare_integers(ptr %p, i64 %n) {
; CHECK-LABEL: @compare_integers(
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: ret i1
  %end = getelementptr i8, ptr %p, i64 %n
  %end.int = ptrtoint ptr %end to i64
  %p.int = ptrtoint ptr %p to i64
  %after = icmp uge i64 %end.int, %p.int
  ret i1 %after
}

define void @foreign_minus_one(ptr %p, i64 %n, i1 %failed) {
; SPATIAL-LABEL: @foreign_minus_one(
; SPATIAL: [[OOB:%.*]] = icmp uge i64 {{.*}}, [[SIZE:%.*]], !nosanitize
; SPATIAL: [[LIMITED:%.*]] = icmp ne i64 [[SIZE]], -1
; SPATIAL: [[REPORT:%.*]] = and i1 [[OOB]], [[LIMITED]]
; SPATIAL: br i1 [[REPORT]]
; SPATIAL: call void @__flexfat_report_oob
; SPATIAL: call void @sink
; TBI-LABEL: @foreign_minus_one(
; TBI-NOT: icmp ne i64 {{.*}}, -1
; TBI: call void @__flexfat_report_oob
; TBI: call void @sink
  %q = getelementptr i8, ptr %p, i64 %n
  %r = select i1 %failed, ptr inttoptr (i64 -1 to ptr), ptr %q
  call void @sink(ptr %r)
  ret void
}
