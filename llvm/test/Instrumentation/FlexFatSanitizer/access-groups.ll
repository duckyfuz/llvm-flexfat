; RUN: opt -passes='flexfat,verify' -S %s -o %t.once
; RUN: FileCheck %s --input-file=%t.once --check-prefixes=CHECK,ON,POINT --implicit-check-not='call void @__flexfat_report_oob'
; RUN: opt -passes='flexfat<whole-access>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON,WHOLE --implicit-check-not='call void @__flexfat_report_oob'
; RUN: opt -passes='flexfat,flexfat,verify' -S %s -o %t.twice
; RUN: diff %t.once %t.twice
; RUN: opt -passes='flexfat<no-range-checks>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,OFF --implicit-check-not='call void @__flexfat_report_oob'
; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON,POINT,TAG --implicit-check-not='call void @__flexfat_report_oob'

; Accesses of one basic block at constant distances from each other are checked
; once, before the first of them, if all of them are certain to execute.
;
; Every report call must be matched by a directive, so the ON and OFF lines give
; the exact number of checks and their position between the accesses.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

@global = global [8 x i8] zeroinitializer

declare ptr @malloc(i64)
declare void @unknown()
declare void @harmless() nounwind willreturn
declare void @may_not_return() nounwind
declare void @may_unwind() willreturn
declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)
declare ptr @same(ptr returned) nounwind willreturn memory(none)

;; Groups.

; The first access is neither the lowest nor the highest: the range is
; [q - 2, q + 3).
define i8 @out_of_order(ptr %p, i64 %i) {
; CHECK-LABEL: define i8 @out_of_order(
; ON: icmp ugt i64 5,
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q
; TAG-NOT: call void @__flexfat_report_temporal
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %above
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %below
; CHECK: ret i8
  %q = getelementptr i8, ptr %p, i64 %i
  %above = getelementptr i8, ptr %q, i64 2
  %below = getelementptr i8, ptr %q, i64 -2
  %a = load i8, ptr %q
  %b = load i8, ptr %above
  %c = load i8, ptr %below
  %ab = add i8 %a, %b
  %abc = add i8 %ab, %c
  ret i8 %abc
}

; A load and a store of one address.
define void @same_address(ptr %p) {
; CHECK-LABEL: define void @same_address(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i32, ptr %p
; OFF: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i32 %w, ptr %p
; CHECK: ret void
  %v = load i32, ptr %p
  %w = add i32 %v, 1
  store i32 %w, ptr %p
  ret void
}

; The access that starts last does not end last.
define i64 @wide_first(ptr %p) {
; CHECK-LABEL: define i64 @wide_first(
; POINT: icmp ugt i64 5,
; WHOLE: icmp ugt i64 8,
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 8, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i64, ptr %p
; TAG-NOT: call void @__flexfat_report_temporal
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q
; CHECK: ret i64
  %a = load i64, ptr %p
  %q = getelementptr i8, ptr %p, i64 4
  %b = load i8, ptr %q
  %c = zext i8 %b to i64
  %sum = add i64 %a, %c
  ret i64 %sum
}

define i64 @wide_last(ptr %p) {
; CHECK-LABEL: define i64 @wide_last(
; POINT: icmp ugt i64 5,
; WHOLE: icmp ugt i64 12,
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %p
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i64, ptr %q
; CHECK: ret i64
  %a = load i8, ptr %p
  %q = getelementptr i8, ptr %p, i64 4
  %b = load i64, ptr %q
  %c = zext i8 %a to i64
  %sum = add i64 %b, %c
  ret i64 %sum
}

; Two objects have one group each, even if their accesses alternate.
define i8 @interleaved(ptr %p, ptr %q) {
; CHECK-LABEL: define i8 @interleaved(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %p
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q
; TAG-NOT: call void @__flexfat_report_temporal
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %p1
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q1
; CHECK: ret i8
  %a = load i8, ptr %p
  %b = load i8, ptr %q
  %p1 = getelementptr i8, ptr %p, i64 1
  %c = load i8, ptr %p1
  %q1 = getelementptr i8, ptr %q, i64 1
  %d = load i8, ptr %q1
  %ab = add i8 %a, %b
  %cd = add i8 %c, %d
  %sum = add i8 %ab, %cd
  ret i8 %sum
}

; The second object is only known after the first access.
define i8 @loaded_root(ptr %p) {
; CHECK-LABEL: define i8 @loaded_root(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: %q = load ptr, ptr %p
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %p1
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q1
; CHECK: ret i8
  %q = load ptr, ptr %p
  %a = load i8, ptr %q
  %p1 = getelementptr i8, ptr %p, i64 8
  %b = load i8, ptr %p1
  %q1 = getelementptr i8, ptr %q, i64 1
  %c = load i8, ptr %q1
  %ab = add i8 %a, %b
  %sum = add i8 %ab, %c
  ret i8 %sum
}

; Calls that always return do not end a group.
define i8 @harmless_call(ptr %p) {
; CHECK-LABEL: define i8 @harmless_call(
; ON: icmp ugt i64 2,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %p
; CHECK: call void @harmless()
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q
; CHECK: ret i8
  %a = load i8, ptr %p
  call void @harmless()
  %q = getelementptr i8, ptr %p, i64 1
  %b = load i8, ptr %q
  %sum = add i8 %a, %b
  ret i8 %sum
}

; Neither do memory intrinsics, which keep checks of their own.
define i8 @memcpy_between(ptr %p, ptr %other) {
; CHECK-LABEL: define i8 @memcpy_between(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %p
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: call void @llvm.memcpy
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q
; CHECK: ret i8
  %a = load i8, ptr %p
  %dest = getelementptr i8, ptr %p, i64 8
  call void @llvm.memcpy.p0.p0.i64(ptr %dest, ptr %other, i64 8, i1 false)
  %q = getelementptr i8, ptr %p, i64 1
  %b = load i8, ptr %q
  %sum = add i8 %a, %b
  ret i8 %sum
}

; Each stored pointer still has its escape check.
define void @stored_pointers(ptr %p, ptr %object, i64 %i, i64 %j) {
; CHECK-LABEL: define void @stored_pointers(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; ON: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: store ptr %x, ptr %p
; OFF: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: store ptr %y, ptr %q
; CHECK: ret void
  %x = getelementptr i8, ptr %object, i64 %i
  %y = getelementptr i8, ptr %object, i64 %j
  store ptr %x, ptr %p
  %q = getelementptr i8, ptr %p, i64 8
  store ptr %y, ptr %q
  ret void
}

;; Loops.

; The loop can end in the middle of an iteration, so nothing can be checked
; before it. The accesses in each block still form a group.
define void @early_exit(ptr %p, i64 %n) {
; CHECK-LABEL: define void @early_exit(
; CHECK: loop:
; ON: icmp ugt i64 2,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q0
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q1
; CHECK: latch:
; ON: icmp ugt i64 2,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; ON: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %q2
; OFF: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %q3
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %latch ]
  %q0 = getelementptr i8, ptr %p, i64 %i
  %a = load i8, ptr %q0
  %q1 = getelementptr i8, ptr %q0, i64 1
  %b = load i8, ptr %q1
  %stop = icmp eq i8 %a, %b
  br i1 %stop, label %exit, label %latch
latch:
  %q2 = getelementptr i8, ptr %q0, i64 2
  store i8 0, ptr %q2
  %q3 = getelementptr i8, ptr %q0, i64 3
  store i8 0, ptr %q3
  %next = add i64 %i, 4
  %more = icmp ult i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; A pointer advanced with ++ in a loop whose length is unknown.
define void @pointer_walk(ptr %p) {
; CHECK-LABEL: define void @pointer_walk(
; CHECK: loop:
; ON: icmp ugt i64 2,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q1
; CHECK: ret void
entry:
  br label %loop
loop:
  %q = phi ptr [ %p, %entry ], [ %q2, %loop ]
  %a = load i8, ptr %q
  %q1 = getelementptr i8, ptr %q, i64 1
  %b = load i8, ptr %q1
  %q2 = getelementptr i8, ptr %q, i64 2
  %more = icmp ne i8 %a, %b
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Accesses that it does not cover can still form a group in the same loop.
define void @loop_range_and_group(ptr %p, ptr %index, i32 %n) {
; CHECK-LABEL: define void @loop_range_and_group(
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: loop:
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i64, ptr %slot
; ON: icmp ugt i64 2,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; ON: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %q
; OFF: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %q1
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %slot = getelementptr i64, ptr %index, i64 %i
  %j = load i64, ptr %slot
  %q = getelementptr i8, ptr %p, i64 %j
  store i8 0, ptr %q
  %q1 = getelementptr i8, ptr %q, i64 1
  store i8 0, ptr %q1
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

;; Instructions that end a group.

; The accesses after the call are a second group.
define i8 @unknown_call(ptr %p) {
; CHECK-LABEL: define i8 @unknown_call(
; ON: icmp ugt i64 2,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %p
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %p1
; CHECK: call void @unknown()
; ON: icmp ugt i64 2,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %p2
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %p3
; CHECK: ret i8
  %a = load i8, ptr %p
  %p1 = getelementptr i8, ptr %p, i64 1
  %b = load i8, ptr %p1
  call void @unknown()
  %p2 = getelementptr i8, ptr %p, i64 2
  %c = load i8, ptr %p2
  %p3 = getelementptr i8, ptr %p, i64 3
  %d = load i8, ptr %p3
  %ab = add i8 %a, %b
  %cd = add i8 %c, %d
  %sum = add i8 %ab, %cd
  ret i8 %sum
}

define void @call_may_not_return(ptr %p) {
; CHECK-LABEL: define void @call_may_not_return(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %p
; CHECK: call void @may_not_return()
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %q
; CHECK: ret void
  store i8 0, ptr %p
  call void @may_not_return()
  %q = getelementptr i8, ptr %p, i64 1
  store i8 0, ptr %q
  ret void
}

define void @call_may_unwind(ptr %p) {
; CHECK-LABEL: define void @call_may_unwind(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %p
; CHECK: call void @may_unwind()
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %q
; CHECK: ret void
  store i8 0, ptr %p
  call void @may_unwind()
  %q = getelementptr i8, ptr %p, i64 1
  store i8 0, ptr %q
  ret void
}

;; Accesses that keep their own checks.

; The 32-bit index can wrap around, so its successor may be far away.
define i8 @wrapping_index(ptr %p, i32 %i) {
; CHECK-LABEL: define i8 @wrapping_index(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q0
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q1
; CHECK: ret i8
  %i.wide = zext i32 %i to i64
  %q0 = getelementptr i8, ptr %p, i64 %i.wide
  %a = load i8, ptr %q0
  %i1 = add i32 %i, 1
  %i1.wide = zext i32 %i1 to i64
  %q1 = getelementptr i8, ptr %p, i64 %i1.wide
  %b = load i8, ptr %q1
  %sum = add i8 %a, %b
  ret i8 %sum
}

define i8 @unrelated_offsets(ptr %p, i64 %i, i64 %j) {
; CHECK-LABEL: define i8 @unrelated_offsets(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q0
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q1
; CHECK: ret i8
  %q0 = getelementptr i8, ptr %p, i64 %i
  %a = load i8, ptr %q0
  %q1 = getelementptr i8, ptr %p, i64 %j
  %b = load i8, ptr %q1
  %sum = add i8 %a, %b
  ret i8 %sum
}

define void @conditional(ptr %p, i1 %c) {
; CHECK-LABEL: define void @conditional(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %p
; CHECK: then:
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  store i8 0, ptr %p
  br i1 %c, label %then, label %exit
then:
  %q = getelementptr i8, ptr %p, i64 1
  store i8 0, ptr %q
  br label %exit
exit:
  ret void
}

; Only accesses of a fixed width are grouped.
define void @scalable_vectors(ptr %p) {
; CHECK-LABEL: define void @scalable_vectors(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store <vscale x 4 x i32> zeroinitializer, ptr %p
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store <vscale x 4 x i32> splat (i32 1), ptr %p
; CHECK: ret void
  store <vscale x 4 x i32> zeroinitializer, ptr %p
  store <vscale x 4 x i32> splat (i32 1), ptr %p
  ret void
}

define void @no_optimization(ptr %p) noinline optnone {
; CHECK-LABEL: define void @no_optimization(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 0, ptr %p
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 0, ptr %q
; CHECK: ret void
  store i8 0, ptr %p
  %q = getelementptr i8, ptr %p, i64 1
  store i8 0, ptr %q
  ret void
}

; An access excluded from instrumentation does not count as a member.
define void @nosanitize(ptr %p) {
; CHECK-LABEL: define void @nosanitize(
; CHECK: store i8 0, ptr %p
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %q
; CHECK: ret void
  store i8 0, ptr %p, !nosanitize !0
  %q = getelementptr i8, ptr %p, i64 1
  store i8 0, ptr %q
  ret void
}

;; Accesses that need no check do not get one from grouping.

define void @stack_and_global() {
; CHECK-LABEL: define void @stack_and_global(
; CHECK: ret void
  %stack = alloca [8 x i8]
  store i8 0, ptr %stack
  %stack1 = getelementptr i8, ptr %stack, i64 1
  store i8 0, ptr %stack1
  store i8 0, ptr @global
  store i8 0, ptr getelementptr (i8, ptr @global, i64 1)
  ret void
}

define void @known_size() {
; CHECK-LABEL: define void @known_size(
; CHECK: ret void
  %p = call ptr @malloc(i64 16)
  store i32 0, ptr %p
  %q = getelementptr i8, ptr %p, i64 4
  store i32 0, ptr %q
  ret void
}

; The first access is known to be in bounds, but the other two are not.
define void @partly_known_size() {
; CHECK-LABEL: define void @partly_known_size(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; ON: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i32 0, ptr %q
; OFF: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i32 0, ptr %r
; CHECK: ret void
  %p = call ptr @malloc(i64 16)
  store i32 0, ptr %p
  %q = getelementptr i8, ptr %p, i64 16
  store i32 0, ptr %q
  %r = getelementptr i8, ptr %p, i64 20
  store i32 0, ptr %r
  ret void
}

!0 = !{}

; The slot of %r is recovered from %r itself, although %r equals %q. The other
; two accesses have the slot of %p and cannot join the first.
define i8 @returned_argument(ptr %p, i64 %i) {
; CHECK-LABEL: define i8 @returned_argument(
; CHECK: %r = call ptr @same(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %r
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q1
; OFF: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i8, ptr %q2
; CHECK: ret i8
  %q = getelementptr i8, ptr %p, i64 %i
  %r = call ptr @same(ptr %q)
  %a = load i8, ptr %r
  %q1 = getelementptr i8, ptr %q, i64 1
  %b = load i8, ptr %q1
  %q2 = getelementptr i8, ptr %q, i64 2
  %c = load i8, ptr %q2
  %ab = add i8 %a, %b
  %abc = add i8 %ab, %c
  ret i8 %abc
}

; Scalar evolution knows that %s is %e, but the slot of %s is recovered from %s
; itself. The store through %t must not be checked against it.
define void @constant_select(ptr %p, ptr %other) {
; CHECK-LABEL: define void @constant_select(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 1, ptr %s
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 1, ptr %t
; CHECK: ret void
  %e = getelementptr i8, ptr %p, i64 64
  %s = select i1 true, ptr %e, ptr %other
  store i8 1, ptr %s
  %t = getelementptr i8, ptr %p, i64 72
  store i8 1, ptr %t
  ret void
}

; It also knows that %q is %p plus the largest offset.
define void @selected_maximum(ptr %p, i64 %x, i64 %y, i64 %z) {
; CHECK-LABEL: define void @selected_maximum(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 1, ptr %q
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 2, ptr %next
; CHECK: ret void
  %px = getelementptr i8, ptr %p, i64 %x
  %py = getelementptr i8, ptr %p, i64 %y
  %pz = getelementptr i8, ptr %p, i64 %z
  %xy = icmp ugt i64 %x, %y
  %m = select i1 %xy, i64 %x, i64 %y
  %r = select i1 %xy, ptr %px, ptr %py
  %zm = icmp ugt i64 %z, %m
  %max = select i1 %zm, i64 %z, i64 %m
  %q = select i1 %zm, ptr %pz, ptr %r
  store i8 1, ptr %q
  %i = add i64 %max, 1
  %next = getelementptr i8, ptr %p, i64 %i
  store i8 2, ptr %next
  ret void
}

; %q always equals %p plus 4 * %i, but its slot is recovered through a PHI.
define void @pointer_phi(ptr %p, i32 %stop) {
; CHECK-LABEL: define void @pointer_phi(
; CHECK: {{^}}loop:
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i32, ptr %q,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: load i32, ptr %x,
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = phi ptr [ %p, %entry ], [ %q.next, %loop ]
  %a = load i32, ptr %q
  %next = add nuw nsw i64 %i, 1
  %x = getelementptr inbounds i32, ptr %p, i64 %next
  %b = load i32, ptr %x
  %q.next = getelementptr inbounds i32, ptr %q, i64 1
  %ab = add i32 %a, %b
  %more = icmp ne i32 %ab, %stop
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; A pointer in unreachable code can be derived from itself.
define void @unreachable_cycle() {
; CHECK-LABEL: define void @unreachable_cycle(
; CHECK: store i8 1, ptr %p
  ret void
dead:
  %p = getelementptr i8, ptr %p, i64 4
  store i8 1, ptr %p
  br label %dead
}
