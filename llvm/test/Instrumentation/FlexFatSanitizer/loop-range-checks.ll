; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s --check-prefixes=CHECK,POINT
; RUN: opt -passes='flexfat<whole-access>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,WHOLE
; RUN: opt -passes='flexfat<no-range-checks>,verify' -S %s | FileCheck %s --check-prefix=OFF
; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,POINT,TAG

; Accesses that step linearly through one object are checked once, before the
; loop. Everything else keeps its check next to the access.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

; OFF-NOT: flexfat.range

declare void @may_exit()
declare ptr @malloc(i64)
declare ptr @same(ptr returned) nofree nosync nounwind willreturn memory(none)
declare ptr @llvm.ptr.annotation.p0.p0(ptr, ptr, ptr, i32, ptr)

@text = private constant [1 x i8] zeroinitializer

; The load and store share one range. Its length is (n - 1) * 4 plus the
; checked width.
define void @increment(ptr %p, i32 %n) {
; CHECK-LABEL: @increment(
; CHECK: %flexfat.range.travel = mul i64 {{.*}}, 4
; POINT: %flexfat.range.length = add i64 %flexfat.range.travel, 1,
; WHOLE: %flexfat.range.length = add i64 %flexfat.range.travel, 4,
; CHECK-DAG: [[FIRST:%.*]] = add i64 {{.*}}, 0,
; CHECK-DAG: [[LAST:%.*]] = add i64 {{.*}}, %flexfat.range.last,
; CHECK: icmp ne i64 {{.*}}, -1
; CHECK: [[LOW_IS_OOB:%.*]] = icmp uge i64
; CHECK: br i1 [[LOW_IS_OOB]], label %[[LOW:[0-9]+]], label %[[REST:[0-9]+]]
; CHECK: [[LOW]]:
; CHECK: call void @__flexfat_report_oob(i64 [[FIRST]], {{.*}}, i32 0)
; CHECK: [[REST]]:
; CHECK: call void @__flexfat_report_oob(i64 [[LAST]], {{.*}}, i32 0)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 4, i32 0, i32 {{.*}})
; CHECK: loop:
; CHECK-NOT: call void @__flexfat_report_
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
; POINT: %flexfat.range.length = add i64 %flexfat.range.travel, 3,
; CHECK: add i64 %flexfat.{{root.int|raw}}, 0,
; CHECK: call void @__flexfat_report_oob(
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: loop:
; CHECK-NOT: call void @__flexfat_report_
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
; CHECK: sub i64 {{.*}}, %flexfat.range.travel
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: loop:
; CHECK-NOT: call void @__flexfat_report_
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

; A 64-bit count times the stride can wrap, so an oversized count is reduced to
; one that still leaves every slot.
define void @wide_count(ptr %p, i64 %n) {
; CHECK-LABEL: @wide_count(
; CHECK: [[COUNT:%[0-9]+]] = call i64 @llvm.umin.i64(i64 {{.*}}, i64 1099511627776)
; CHECK: %flexfat.range.travel = mul i64 [[COUNT]], 8
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK-NOT: call void @__flexfat_report_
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
; CHECK-NOT: call void @__flexfat_report_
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
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: loop:
; CHECK-NOT: call void @__flexfat_report_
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
; CHECK-NOT: flexfat.range
; CHECK: loop:
; CHECK: access:
; CHECK: call void @__flexfat_report_oob(
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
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
; CHECK-NOT: flexfat.range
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
; CHECK-NOT: flexfat.range
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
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
; CHECK: %flexfat.range.travel
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 8, i32 0, i32 {{.*}})
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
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
; CHECK-NOT: flexfat.range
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
; POINT: %flexfat.range.last = add i64 {{.*}}, 4,
; WHOLE: %flexfat.range.last = add i64 {{.*}}, 0,
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK-NOT: call void @__flexfat_report_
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
; POINT: %flexfat.range.last = add i64 {{.*}}, 4,
; WHOLE: %flexfat.range.last = add i64 {{.*}}, 0,
; CHECK: call void @__flexfat_report_oob(
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 8, i32 0, i32 {{.*}})
; CHECK: loop:
; CHECK-NOT: call void @__flexfat_report_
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

; A vectorized loop that leaves the last one to four iterations to a scalar
; loop. Its counter meets the bound exactly.
define void @scalar_remainder(ptr %p, i64 %n) {
; CHECK-LABEL: @scalar_remainder(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK-NOT: call void @__flexfat_report_
; CHECK: ret void
entry:
  %rem = and i64 %n, 3
  %none = icmp eq i64 %rem, 0
  %left = select i1 %none, i64 4, i64 %rem
  %end = sub i64 %n, %left
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i32 0, ptr %q
  %next = add nuw i64 %i, 4
  %more = icmp ne i64 %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The same for one or two iterations.
define void @scalar_remainder_2(ptr %p, i64 %n) {
; CHECK-LABEL: @scalar_remainder_2(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK-NOT: call void @__flexfat_report_
; CHECK: ret void
entry:
  %neg = or i64 %n, -2
  %end = add i64 %neg, %n
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i16 0, ptr %q
  %next = add nuw i64 %i, 2
  %more = icmp ne i64 %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Here the bound is no multiple of the step.
define void @other_remainder(ptr %p, i64 %n) {
; CHECK-LABEL: @other_remainder(
; CHECK-NOT: flexfat.range
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: ret void
entry:
  %rem = and i64 %n, 3
  %none = icmp eq i64 %rem, 0
  %left = select i1 %none, i64 4, i64 %rem
  %end = sub i64 %n, %left
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i32 0, ptr %q
  %next = add nuw i64 %i, 8
  %more = icmp ne i64 %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; A 32-bit counter that starts at one can only step over its bound after
; leaving the largest slot. One that starts anywhere can do so at once.
define void @step_over_far_end(ptr %p, i32 %n) {
; CHECK-LABEL: @step_over_far_end(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK-NOT: call void @__flexfat_report_
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i32 [ 1, %entry ], [ %next, %loop ]
  %wide = sext i32 %i to i64
  %q = getelementptr [64 x i32], ptr %p, i64 %wide
  store i8 0, ptr %q
  %next = add nsw i32 %i, 2
  %more = icmp slt i32 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @step_over_near_end(ptr %p, i64 %s, i64 %n) {
; CHECK-LABEL: @step_over_near_end(
; CHECK-NOT: flexfat.range
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ %s, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nsw i64 %i, 2
  %more = icmp slt i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Accesses with the same start but different steps need a range each.
define void @two_steps(ptr %p, i32 %n) {
; CHECK-LABEL: define void @two_steps(
; CHECK: %flexfat.range.travel = mul i64 {{.*}}, 1,
; CHECK: %flexfat.range.travel{{[0-9]+}} = mul i64 {{.*}}, 2,
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_oob(
; CHECK: {{^}}loop:
; CHECK-NOT: call void @__flexfat_report_
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %i2 = shl i64 %i, 1
  %r = getelementptr i8, ptr %p, i64 %i2
  store i8 0, ptr %q
  store i8 1, ptr %r
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; An address that does not change only needs a count that can be computed.
define void @same_address(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @same_address(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_oob(
; CHECK: {{^}}loop:
; CHECK-NOT: call void @__flexfat_report_
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  store i8 0, ptr %p
  %next = add nuw i64 %i, 2
  %more = icmp ne i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The inner loop may never end, so the next access may not execute.
define void @outer_loop(ptr %p, i32 %n, ptr %flag) {
; CHECK-LABEL: define void @outer_loop(
; CHECK-NOT: flexfat.range
; CHECK: {{^}}outer:
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %outer
outer:
  %i = phi i64 [ 0, %entry ], [ %next, %latch ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  br label %inner
inner:
  %f = load volatile i32, ptr %flag
  %wait = icmp eq i32 %f, 0
  br i1 %wait, label %inner, label %latch
latch:
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %outer, label %exit
exit:
  ret void
}

; The same holds for a cycle with two entries.
define void @irreducible(ptr %p, i32 %n, i1 %c, ptr %flag) {
; CHECK-LABEL: define void @irreducible(
; CHECK-NOT: flexfat.range
; CHECK: {{^}}loop:
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %latch ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  br i1 %c, label %x, label %y
x:
  %fx = load volatile i32, ptr %flag
  %wx = icmp eq i32 %fx, 0
  br i1 %wx, label %y, label %latch
y:
  br label %x
latch:
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The step is too large.
define void @top_byte_step(ptr %p, i32 %n) {
; CHECK-LABEL: define void @top_byte_step(
; CHECK-NOT: flexfat.range
; CHECK: {{^}}loop:
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %o = shl i64 %i, 56
  %q = getelementptr i8, ptr %p, i64 %o
  store i8 0, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The address does not have one base: scalar evolution sees the larger pointer.
define void @larger_pointer(ptr %a, ptr %b, i32 %n) {
; CHECK-LABEL: define void @larger_pointer(
; CHECK-NOT: flexfat.range
; CHECK: {{^}}loop:
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %ai = ptrtoint ptr %a to i64
  %bi = ptrtoint ptr %b to i64
  %c = icmp ugt ptr %a, %b
  %p = select i1 %c, ptr %a, ptr %b
  %count = zext i32 %n to i64
  br label %loop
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

; Scalar evolution looks through the call, but the slot of %r is recovered from
; %r itself. %p may point to another object, or to memory that is not managed.
define void @returned_argument(ptr %p, i64 %offset, i32 %n) {
; CHECK-LABEL: @returned_argument(
; CHECK-NOT: flexfat.range
; CHECK: {{^}}loop:
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %x
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  %q = getelementptr i8, ptr %p, i64 %offset
  %r = call ptr @same(ptr %q)
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %x = getelementptr i8, ptr %r, i64 %i
  %v = load i8, ptr %x
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The same holds for an annotation, here of a different address each time.
define void @annotated_pointer(ptr %p, i32 %n) {
; CHECK-LABEL: @annotated_pointer(
; CHECK-NOT: flexfat.range
; CHECK: {{^}}loop:
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0)
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %r
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %r = call ptr @llvm.ptr.annotation.p0.p0(ptr %q, ptr @text, ptr @text, i32 1, ptr null)
  %v = load i8, ptr %r
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The size of the object is known, so the access needs no check.
define void @known_size(i32 %n) {
; CHECK-LABEL: @known_size(
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: ret void
entry:
  %p = call ptr @malloc(i64 16)
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %next, %loop ]
  %v = load volatile i8, ptr %p
  %next = add nuw i32 %i, 1
  %more = icmp ult i32 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}
