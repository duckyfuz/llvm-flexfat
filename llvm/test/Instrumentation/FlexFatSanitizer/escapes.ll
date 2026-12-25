; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s --check-prefixes=CHECK,SPATIAL
; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s --check-prefixes=TBI

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

declare ptr @malloc(i64)
declare void @free(ptr)
declare ptr @realloc(ptr, i64)
declare void @_ZdlPv(ptr)
declare void @custom_free(ptr allocptr, ptr) allockind("free")
declare ptr @custom_realloc(ptr, ptr allocptr, i64) allockind("realloc") allocsize(2)
declare void @sink(ptr)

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

define void @realloc_derived(i64 %n) {
; CHECK-LABEL: @realloc_derived(
; CHECK: call void @__flexfat_report_oob
; CHECK: call ptr @realloc
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  %r = call ptr @realloc(ptr %q, i64 32)
  ret void
}

define void @delete_derived(i64 %n) {
; CHECK-LABEL: @delete_derived(
; CHECK: call void @__flexfat_report_oob
; CHECK: call void @_ZdlPv
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  call void @_ZdlPv(ptr %q)
  ret void
}

define void @custom_free_both_operands(i64 %n, ptr %other) {
; CHECK-LABEL: @custom_free_both_operands(
; CHECK: call void @__flexfat_report_oob
; CHECK: call void @__flexfat_report_oob
; CHECK: call void @custom_free
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  %r = getelementptr i8, ptr %other, i64 %n
  call void @custom_free(ptr %q, ptr %r)
  ret void
}

define void @custom_free_same_operand(i64 %n) {
; CHECK-LABEL: @custom_free_same_operand(
; CHECK-COUNT-1: call void @__flexfat_report_oob
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: call void @custom_free
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  call void @custom_free(ptr %q, ptr %q)
  ret void
}

define void @custom_realloc_both_operands(i64 %n, ptr %other) {
; CHECK-LABEL: @custom_realloc_both_operands(
; CHECK: call void @__flexfat_report_oob
; CHECK: call void @__flexfat_report_oob
; CHECK: call ptr @custom_realloc
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 %n
  %r = getelementptr i8, ptr %other, i64 %n
  %new = call ptr @custom_realloc(ptr %r, ptr %q, i64 32)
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

define void @free_one_past_end() {
; CHECK-LABEL: @free_one_past_end(
; CHECK: call void @__flexfat_report_oob
; CHECK: call void @free
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 16
  call void @free(ptr %q)
  ret void
}

define void @realloc_one_past_end() {
; CHECK-LABEL: @realloc_one_past_end(
; CHECK: call void @__flexfat_report_oob
; CHECK: call ptr @realloc
  %p = call ptr @malloc(i64 16)
  %q = getelementptr i8, ptr %p, i64 16
  %r = call ptr @realloc(ptr %q, i64 32)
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

define void @realloc_allocation() {
; CHECK-LABEL: @realloc_allocation(
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: call ptr @realloc
  %p = call ptr @malloc(i64 16)
  %r = call ptr @realloc(ptr %p, i64 32)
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

define void @foreign_minus_one() {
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
  call void @sink(ptr inttoptr (i64 -1 to ptr))
  ret void
}
