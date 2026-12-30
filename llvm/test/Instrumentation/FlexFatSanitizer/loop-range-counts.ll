; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s --implicit-check-not='call void @__flexfat_report_oob'
; RUN: opt -passes='flexfat<whole-access>,verify' -S %s | FileCheck %s --implicit-check-not='call void @__flexfat_report_oob'
; RUN: opt -passes='flexfat,flexfat,verify' -S %s | FileCheck %s --implicit-check-not='call void @__flexfat_report_oob'

; A range check before a loop is only equivalent to the checks it replaces if
; the iteration count is exact. Scalar evolution may instead return a count that
; assumes that the loop ends, or that its counter does not wrap around. A loop
; that breaks the assumption leaves the object, which must still be reported.
;
; Every report call must be matched by a directive.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

;; The count can be too small: the checks stay in the loop.

; If n is odd, the counter steps over it.
define void @ne_step_2(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_step_2(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, 2
  %more = icmp ne i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The counter cannot wrap here, but it leaves the object long before.
define void @ne_step_2_nuw(ptr %p, i64 %n) {
; CHECK-LABEL: define void @ne_step_2_nuw(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nuw i64 %i, 2
  %more = icmp ne i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; n = 7.
define void @ne_step_3(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_step_3(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nuw i64 %i, 3
  %more = icmp ne i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; n = 6, with an int counter.
define void @ne_step_4_int(ptr %p, i32 %n) mustprogress {
; CHECK-LABEL: define void @ne_step_4_int(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %next, %loop ]
  %wide = sext i32 %i to i64
  %q = getelementptr i8, ptr %p, i64 %wide
  store i8 0, ptr %q
  %next = add nsw i32 %i, 4
  %more = icmp ne i32 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; n = 7, downwards.
define void @ne_step_minus_3(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_step_minus_3(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ %n, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nsw i64 %i, -3
  %more = icmp ne i64 %next, 0
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The distance is only a multiple of 4.
define void @ne_partial_multiple(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_partial_multiple(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %end = and i64 %n, -4
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nuw i64 %i, 8
  %more = icmp ne i64 %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The bound is a multiple of 4, but the start is not.
define void @ne_unaligned_start(ptr %p, i64 %s, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_unaligned_start(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %end = and i64 %n, -4
  br label %loop
loop:
  %i = phi i64 [ %s, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nuw i64 %i, 4
  %more = icmp ne i64 %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Never ends if n is the largest integer, for example after n - 1 wraps.
define void @ule_maximum(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ule_maximum(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, 1
  %more = icmp ule i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Never ends if n is zero.
define void @uge_minimum(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @uge_minimum(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 9, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, -1
  %more = icmp uge i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @uge_minimum_step_2(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @uge_minimum_step_2(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 9, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, -2
  %more = icmp uge i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Never ends if n is the smallest integer.
define void @sge_minimum(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @sge_minimum(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 9, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, -1
  %more = icmp sge i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Counts away from its bound, for example if n = 20.
define void @slt_downward(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @slt_downward(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 9, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nsw i64 %i, -1
  %more = icmp slt i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; A pointer steps over the end if n is odd.
define void @pointer_ne_step_2(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @pointer_ne_step_2(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %end = getelementptr i8, ptr %p, i64 %n
  br label %loop
loop:
  %q = phi ptr [ %p, %entry ], [ %next, %loop ]
  store i8 0, ptr %q
  %next = getelementptr inbounds i8, ptr %q, i64 2
  %more = icmp ne ptr %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Each step is one element, but the end may be inside an element.
define void @pointer_ne_element(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @pointer_ne_element(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %end = getelementptr i8, ptr %p, i64 %n
  br label %loop
loop:
  %q = phi ptr [ %p, %entry ], [ %next, %loop ]
  store i8 0, ptr %q
  %next = getelementptr inbounds i32, ptr %q, i64 1
  %more = icmp ne ptr %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; An extended unsigned bound can still be zero.
define void @uge_minimum_extended(ptr %p, i32 %n) mustprogress {
; CHECK-LABEL: define void @uge_minimum_extended(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %bound = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 9, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nsw i64 %i, -1
  %done = icmp ult i64 %next, %bound
  br i1 %done, label %exit, label %loop
exit:
  ret void
}

; A narrow counter wraps around long before the address leaves a large object.
define void @ule_maximum_narrow(ptr %p, i8 %n) mustprogress {
; CHECK-LABEL: define void @ule_maximum_narrow(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i8 [ 0, %entry ], [ %next, %loop ]
  %q = phi ptr [ %p, %entry ], [ %q.next, %loop ]
  store i8 0, ptr %q
  %q.next = getelementptr i8, ptr %q, i64 1
  %next = add i8 %i, 1
  %more = icmp ule i8 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @ult_step_2_narrow(ptr %p, i8 %n) mustprogress {
; CHECK-LABEL: define void @ult_step_2_narrow(
; CHECK: loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i8 [ 0, %entry ], [ %next, %loop ]
  %q = phi ptr [ %p, %entry ], [ %q.next, %loop ]
  store i8 0, ptr %q
  %q.next = getelementptr i8, ptr %q, i64 1
  %next = add i8 %i, 2
  %more = icmp ult i8 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

;; The count is exact: one check before the loop is enough.

define void @ne_step_1(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_step_1(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, 1
  %more = icmp ne i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @ne_step_minus_1(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_step_minus_1(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ %n, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, -1
  %more = icmp ne i64 %next, 0
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @ult_step_1(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ult_step_1(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, 1
  %more = icmp ult i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @slt_step_1(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @slt_step_1(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nsw i64 %i, 1
  %more = icmp slt i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @ugt_step_minus_1(ptr %p, i64 %s, i64 %n) mustprogress {
; CHECK-LABEL: define void @ugt_step_minus_1(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ %s, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, -1
  %more = icmp ugt i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @sgt_step_minus_1(ptr %p, i64 %s, i64 %n) mustprogress {
; CHECK-LABEL: define void @sgt_step_minus_1(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ %s, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nsw i64 %i, -1
  %more = icmp sgt i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @slt_step_2(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @slt_step_2(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nsw i64 %i, 2
  %more = icmp slt i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The form of a vectorized loop.
define void @ne_step_4_masked(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_step_4_masked(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %end = and i64 %n, -4
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nuw i64 %i, 4
  %more = icmp ne i64 %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @ne_step_8_masked(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_step_8_masked(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %end = and i64 %n, -8
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nuw i64 %i, 8
  %more = icmp ne i64 %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @ne_step_16_masked(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_step_16_masked(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %end = and i64 %n, -16
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nuw i64 %i, 16
  %more = icmp ne i64 %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @ne_step_16_divided(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_step_16_divided(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %blocks = udiv i64 %n, 16
  %end = mul nuw i64 %blocks, 16
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nuw i64 %i, 16
  %more = icmp ne i64 %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The address advances by 16 bytes when the counter advances by 4.
define void @ne_step_4_wide_elements(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_step_4_wide_elements(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %end = and i64 %n, -4
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i32, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nuw i64 %i, 4
  %more = icmp ne i64 %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; A vectorized remainder starts where the main loop stopped.
define void @ne_step_8_from_16(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @ne_step_8_from_16(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %start = and i64 %n, -16
  %end = and i64 %n, -8
  br label %loop
loop:
  %i = phi i64 [ %start, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add nuw i64 %i, 8
  %more = icmp ne i64 %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @pointer_ne_step_16(ptr %p, i64 %n) mustprogress {
; CHECK-LABEL: define void @pointer_ne_step_16(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  %size = and i64 %n, -16
  %end = getelementptr i8, ptr %p, i64 %size
  br label %loop
loop:
  %q = phi ptr [ %p, %entry ], [ %next, %loop ]
  store i8 0, ptr %q
  %next = getelementptr inbounds i8, ptr %q, i64 16
  %more = icmp ne ptr %next, %end
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

;; The branch to the report must be defined even if the count or the start of
;; the range is not. The checks in the loop would not depend on the count.

; If %n is 1, the loop ends without using %m.
define void @unused_bound(ptr noundef %p, i64 noundef %n, i64 %m) {
; CHECK-LABEL: define void @unused_bound(
; CHECK: freeze i{{[0-9]+}}
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, 1
  %below.n = icmp ult i64 %next, %n
  %below.m = icmp ult i64 %next, %m
  %more = select i1 %below.n, i1 %below.m, i1 false
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @unknown_count(ptr noundef %p, i64 %n) {
; CHECK-LABEL: define void @unknown_count(
; CHECK: freeze i{{[0-9]+}}
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, 1
  %more = icmp ult i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @unknown_start(ptr noundef %p, i64 %s, i64 noundef %n) {
; CHECK-LABEL: define void @unknown_start(
; CHECK: freeze i{{[0-9]+}}
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %offset = add i64 %s, %i
  %q = getelementptr i8, ptr %p, i64 %offset
  store i8 0, ptr %q
  %next = add i64 %i, 1
  %more = icmp ult i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @undef_count(ptr noundef %p) {
; CHECK-LABEL: define void @undef_count(
; CHECK-NOT: {{= (add|sub|mul|icmp|select|or|and) .*(undef|poison)}}
; CHECK: call void @__flexfat_report_oob(
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, 1
  %more = icmp ne i64 %next, undef
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @defined_count(ptr noundef %p, i64 noundef %n) {
; CHECK-LABEL: define void @defined_count(
; CHECK: call void @__flexfat_report_oob(
; CHECK: loop:
; CHECK: store i8 0, ptr %q
; CHECK: ret void
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 0, ptr %q
  %next = add i64 %i, 1
  %more = icmp ult i64 %next, %n
  br i1 %more, label %loop, label %exit
exit:
  ret void
}
