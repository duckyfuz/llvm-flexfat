; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s --check-prefixes=CHECK,POINT
; RUN: opt -passes='flexfat<whole-access>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,WHOLE
; RUN: opt -passes='flexfat,flexfat,verify' -S %s | FileCheck %s --check-prefixes=CHECK,POINT
; RUN: opt -passes='flexfat<no-loop-range-checks>,verify' -S %s | FileCheck %s --check-prefix=OFF
; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s --check-prefix=OFF

; Accesses that step linearly through one object are checked once, before the
; loop. Everything else keeps its check next to the access.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

; OFF-NOT: flexfat.loop

declare void @may_exit()

; The load and store share one range. Its length is (n - 1) * 4 plus the
; checked width.
define void @increment(ptr %p, i32 %n) {
; CHECK-LABEL: @increment(
; CHECK: %flexfat.loop.travel = mul i64 {{.*}}, 4
; POINT: %flexfat.loop.length = add i64 %flexfat.loop.travel, 1,
; WHOLE: %flexfat.loop.length = add i64 %flexfat.loop.travel, 4,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: loop:
; CHECK-NOT: __flexfat_report_oob
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i32, ptr %p, i64 %i
  %v = load i32, ptr %q
  %w = add i32 %v, 1
  store i32 %w, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; q[-1], q[0] and q[1] share one range starting at q[-1].
define void @stencil(ptr %p, i32 %n) {
; CHECK-LABEL: @stencil(
; POINT: %flexfat.loop.length = add i64 %flexfat.loop.travel, 3,
; CHECK: add i64 %flexfat.root.int, 0,
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK-NOT: __flexfat_report_oob
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 1, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %left = getelementptr i8, ptr %q, i64 -1
  %right = getelementptr i8, ptr %q, i64 1
  %a = load i8, ptr %q
  %b = load i8, ptr %left
  %c = load i8, ptr %right
  %ab = add i8 %a, %b
  %abc = add i8 %ab, %c
  store i8 %abc, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; A downward walk starts its range at the last iteration's address.
define void @downward(ptr %p, i32 %n) {
; CHECK-LABEL: @downward(
; CHECK: sub i64 {{.*}}, %flexfat.loop.travel
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: loop:
; CHECK-NOT: __flexfat_report_oob
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ %count, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, -1
  %more = icmp ne i64 %next, 0
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; A 64-bit count times the stride can wrap, so an oversized count must select
; a length that always fails.
define void @wide_count(ptr %p, i64 %n) {
; CHECK-LABEL: @wide_count(
; CHECK: icmp ugt i64 {{.*}}, 35184372088832,
; CHECK: select i1 {{.*}}, i64 -1, i64 %flexfat.loop.length
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK-NOT: __flexfat_report_oob
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i64, ptr %p, i64 %i
  store i64 0, ptr %q
  %next = add i64 %i, 1
  %more = icmp ne i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The loop has no preheader of its own: the range check must not run when the
; loop is skipped.
define void @guarded(ptr %p, i32 %n) {
; CHECK-LABEL: @guarded(
; CHECK: br i1 %empty, label %exit, label %loop.preheader
; CHECK: loop.preheader:
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK-NOT: __flexfat_report_oob
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  %empty = icmp eq i32 %n, 0
  br i1 %empty, label %exit, label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Two objects need two checks.
define void @copy(ptr %d, ptr %s, i32 %n) {
; CHECK-LABEL: @copy(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: loop:
; CHECK-NOT: __flexfat_report_oob
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %from = getelementptr i8, ptr %s, i64 %i
  %to = getelementptr i8, ptr %d, i64 %i
  %v = load i8, ptr %from
  store i8 %v, ptr %to
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The access might never happen.
define void @conditional(ptr %p, i1 %c, i32 %n) {
; CHECK-LABEL: @conditional(
; CHECK-NOT: flexfat.loop
; CHECK: loop:
; CHECK: access:
; CHECK: call void @__flexfat_report_oob(
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %latch ]
  br i1 %c, label %access, label %latch
access:
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  br label %latch
latch:
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; A break can end the loop before it reaches the end of the range.
define void @early_exit(ptr %p, i32 %n) {
; CHECK-LABEL: @early_exit(
; CHECK-NOT: flexfat.loop
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %latch ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  %stop = icmp eq i8 %v, 0
  br i1 %stop, label %exit, label %latch
latch:
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; So can a call that never returns.
define void @call_may_exit(ptr %p, i32 %n) {
; CHECK-LABEL: @call_may_exit(
; CHECK-NOT: flexfat.loop
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @may_exit()
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  call void @may_exit()
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Loaded indices have no known range.
define void @indirect(ptr %p, ptr %index, i32 %n) {
; CHECK-LABEL: @indirect(
; CHECK: %flexfat.loop.travel
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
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
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Each iteration may visit a different object.
define void @linked_list(ptr %head) {
; CHECK-LABEL: @linked_list(
; CHECK-NOT: flexfat.loop
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: ret void
entry:
  br label %loop
loop:
  %node = phi ptr [ %head, %entry ], [ %next, %loop ]
  %next = load ptr, ptr %node
  %done = icmp eq ptr %next, null
  br i1 %done, label %exit, label %loop
exit:
  ret void
}

; The store starts last, but the load ends last. A range that starts in bounds
; and is too long must blame the access that ends last, in either direction.
define void @mixed_widths(ptr %p, i32 %n) {
; CHECK-LABEL: @mixed_widths(
; POINT: %flexfat.loop.last = add i64 {{.*}}, 4,
; WHOLE: %flexfat.loop.last = add i64 {{.*}}, 0,
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK-NOT: __flexfat_report_oob
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i64, ptr %p, i64 %i
  %v = load i64, ptr %q
  %byte = getelementptr i8, ptr %q, i64 4
  %t = trunc i64 %v to i8
  store i8 %t, ptr %byte
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @mixed_widths_downward(ptr %p, i32 %n) {
; CHECK-LABEL: @mixed_widths_downward(
; POINT: %flexfat.loop.last = add i64 {{.*}}, 4,
; WHOLE: %flexfat.loop.last = add i64 {{.*}}, 0,
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK-NOT: __flexfat_report_oob
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ %count, %entry ], [ %next, %loop ]
  %q = getelementptr i64, ptr %p, i64 %i
  %v = load i64, ptr %q
  %byte = getelementptr i8, ptr %q, i64 4
  %t = trunc i64 %v to i8
  store i8 %t, ptr %byte
  %next = add i64 %i, -1
  %more = icmp ne i64 %next, 0
  br i1 %more, label %loop, label %exit
exit:
  ret void
}
