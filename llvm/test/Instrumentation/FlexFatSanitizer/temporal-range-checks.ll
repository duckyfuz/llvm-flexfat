; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_'
; RUN: opt -passes='flexfat<tbi=last-byte;no-loop-range-checks>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,OFF --implicit-check-not='call void @__flexfat_report_'
; RUN: opt -passes='flexfat<tbi=prior-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_'
; RUN: opt -passes='flexfat<tbi=prior-byte;no-loop-range-checks>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,OFF --implicit-check-not='call void @__flexfat_report_'
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_' %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow;no-loop-range-checks>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,OFF --implicit-check-not='call void @__flexfat_report_' %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_' %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow;no-loop-range-checks>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,OFF --implicit-check-not='call void @__flexfat_report_' %}
; RUN: opt -passes='flexfat<tbi=last-byte;whole-access>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_'
; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s -o %t.last-byte.once
; RUN: opt -passes='flexfat<tbi=last-byte>,flexfat<tbi=last-byte>,verify' -S %s -o %t.last-byte.twice
; RUN: diff %t.last-byte.once %t.last-byte.twice
; RUN: opt -passes='flexfat<tbi=prior-byte>,verify' -S %s -o %t.prior-byte.once
; RUN: opt -passes='flexfat<tbi=prior-byte>,flexfat<tbi=prior-byte>,verify' -S %s -o %t.prior-byte.twice
; RUN: diff %t.prior-byte.once %t.prior-byte.twice
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow>,verify' -S %s -o %t.shadow.once %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow>,flexfat<tbi=shadow>,verify' -S %s -o %t.shadow.twice %}
; RUN: %if !flexfat-custom-config %{ diff %t.shadow.once %t.shadow.twice %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow>,verify' -S %s -o %t.packed-shadow.once %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow>,flexfat<tbi=packed-shadow>,verify' -S %s -o %t.packed-shadow.twice %}
; RUN: %if !flexfat-custom-config %{ diff %t.packed-shadow.once %t.packed-shadow.twice %}

; Temporal modes also check the accesses of a loop or of a group once. If nothing
; can free the object in between, this holds for the tag too.
; temporal-range-blockers.ll has the cases in which something can.
;
; Every report call must be matched by a directive.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

@flag = global i32 0
@from = global [8 x i8] zeroinitializer
@to = global [8 x i8] zeroinitializer

; One bounds check and one tag check before the loop, which blames the first
; access.
define void @increment(ptr %p, i32 %n) {
; CHECK-LABEL: define void @increment(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The first iteration's access is the highest one.
define void @downward(ptr %p, i32 %n) {
; CHECK-LABEL: define void @downward(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 4, i32 1, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 4, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ %count, %entry ], [ %next, %loop ]
  %q = getelementptr i32, ptr %p, i64 %i
  store i32 0, ptr %q
  %next = add i64 %i, -1
  %more = icmp ne i64 %next, 0
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The address does not change.
define void @same_address(ptr %p, i32 %n) {
; CHECK-LABEL: define void @same_address(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load volatile i8, ptr %p
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Two objects need two checks of each kind, and the order of the objects is free.
define void @copy(ptr %p, ptr %s, i32 %n) {
; CHECK-LABEL: define void @copy(
; ON-DAG: call void @__flexfat_report_oob({{.*}}, i32 0)
; ON-DAG: call void @__flexfat_report_oob({{.*}}, i32 1)
; ON-DAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; ON-DAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %from = getelementptr i8, ptr %s, i64 %i
  %v = load i8, ptr %from
  %w = add i8 %v, 1
  store i8 %w, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The conditional access keeps both of its checks. The other one does not.
define void @conditional(ptr %p, i32 %n) {
; CHECK-LABEL: define void @conditional(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}then:
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}latch:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %latch ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  %c = icmp eq i8 %v, 7
  br i1 %c, label %then, label %latch
then:
  store i8 1, ptr %q
  br label %latch
latch:
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The store is first in the function, but the load is first in the loop.
define void @block_order(ptr %p, i32 %n) {
; CHECK-LABEL: define void @block_order(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}latch:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
latch:
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %latch ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  br label %latch
exit:
  ret void
}

; The checks are inside the outer loop, where the call runs before and after
; them, so only the inner loop matters.
define void @nested(ptr %p, i32 %n, i32 %rows) {
; CHECK-LABEL: define void @nested(
; CHECK: {{^}}outer:
; CHECK: call void @unknown()
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}outer.latch:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %outer
outer:
  %row = phi i32 [ 0, %entry ], [ %row.next, %outer.latch ]
  call void @unknown()
  br label %loop
loop:
  %i = phi i64 [ 0, %outer ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %outer.latch
outer.latch:
  call void @unknown()
  %row.next = add i32 %row, 1
  %again = icmp ult i32 %row.next, %rows
  br i1 %again, label %outer, label %exit
exit:
  ret void
}

; Functions without optimization keep their checks.
define void @not_optimized(ptr %p, i32 %n) noinline optnone {
; CHECK-LABEL: define void @not_optimized(
; CHECK: {{^}}loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Scalar evolution looks through the call, but the slot of %r is recovered from
; %r itself. An error could be missed if it was checked with the slot of %p, which
; may not be managed.
define void @returned_argument(ptr %p, i32 %n) {
; CHECK-LABEL: define void @returned_argument(
; CHECK: {{^}}loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %r = call ptr @same(ptr %q)
  %v = load i8, ptr %r
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Scalar evolution looks through an annotation in the same way.
define void @annotated_pointer(ptr %p, i32 %n) {
; CHECK-LABEL: define void @annotated_pointer(
; CHECK: {{^}}loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %r = call ptr @llvm.ptr.annotation.p0.p0(ptr %q, ptr @from, ptr @from, i32 1, ptr null)
  %v = load i8, ptr %r
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; An access of no bytes has no tag check, and is never the one to report.
define void @group_zero_size(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_zero_size(
; CHECK: call void @__flexfat_report_oob(
; CHECK: store {} zeroinitializer, ptr %q,
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q1,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %q2 = getelementptr i8, ptr %q, i64 2
  store {} zeroinitializer, ptr %q
  %v1 = load i8, ptr %q1
  %v2 = load i8, ptr %q2
  ret void
}

define void @loop_zero_size(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_zero_size(
; CHECK: {{^}}loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: store {} zeroinitializer,
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store {} zeroinitializer, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; None of these can free the object or synchronize with a thread that does.

define void @loop_debug_value(ptr %p, i32 %n) !dbg !4 {
; CHECK-LABEL: define void @loop_debug_value(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  store i8 1, ptr %q
    #dbg_value(i64 %i, !5, !DIExpression(), !6)
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void, !dbg !6
}

define void @loop_assume(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_assume(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  store i8 1, ptr %q
  %known = icmp ult i64 %i, 1000
  call void @llvm.assume(i1 %known)
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_harmless_call(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_harmless_call(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  store i8 1, ptr %q
  call void @harmless()
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_readonly_call(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_readonly_call(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  store i8 1, ptr %q
  %r = call i32 @only_reads()
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; Library functions that only read do not wait, but are not marked nosync.
define void @loop_strlen(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_strlen(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  %r = call i64 @strlen(ptr @flag)
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @group_strlen(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_strlen(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  %r = call i64 @strlen(ptr @flag)
  store i8 1, ptr %q1
  ret void
}

; A function that does not access memory cannot wait.
define void @loop_no_memory(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_no_memory(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  %r = call i32 @no_memory()
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @group_no_memory(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_no_memory(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  %r = call i32 @no_memory()
  store i8 1, ptr %q1
  ret void
}

define void @loop_monotonic_load(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_monotonic_load(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  store i8 1, ptr %q
  %f = load atomic i32, ptr @flag monotonic, align 4
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_monotonic_store(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_monotonic_store(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  store i8 1, ptr %q
  store atomic i32 1, ptr @flag monotonic, align 4
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_monotonic_rmw(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_monotonic_rmw(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  store i8 1, ptr %q
  %f = atomicrmw add ptr @flag, i32 1 monotonic
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_monotonic_cmpxchg(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_monotonic_cmpxchg(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  store i8 1, ptr %q
  %f = cmpxchg ptr @flag, i32 0, i32 1 monotonic monotonic
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_lifetime(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_lifetime(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %local = alloca i32
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  call void @llvm.lifetime.start.p0(ptr %local)
  store i32 0, ptr %local
  %v = load i8, ptr %q
  call void @llvm.lifetime.end.p0(ptr %local)
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The same for accesses at constant distances in one block.
define void @group(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  store i8 1, ptr %q1
  ret void
}

; The first access is neither the lowest nor the highest.
define void @group_order(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_order(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 4, i32 0, i32 {{.*}})
; CHECK: load i32, ptr %q4,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  store i8 1, ptr %q1
  %q4 = getelementptr i8, ptr %q, i64 4
  %v = load i32, ptr %q4
  %w = load i8, ptr %q
  ret void
}

; Each object has checks of its own, at its first access.
define void @group_two_objects(ptr %p, ptr %o, i64 %i) {
; CHECK-LABEL: define void @group_two_objects(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 2, i32 0, i32 {{.*}})
; CHECK: load i16, ptr %r,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 2, i32 1, i32 {{.*}})
; CHECK: store i16 1, ptr %r2,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %r = getelementptr i8, ptr %o, i64 %i
  %r2 = getelementptr i8, ptr %r, i64 2
  %v = load i8, ptr %q
  %w = load i16, ptr %r
  store i8 1, ptr %q1
  store i16 1, ptr %r2
  ret void
}

; Calls before the first and after the last access do not matter.
define void @group_blockers_outside(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_blockers_outside(
; CHECK: call void @unknown()
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: call void @unknown()
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  call void @unknown()
  %v = load i8, ptr %q
  store i8 1, ptr %q1
  call void @unknown()
  ret void
}

; None of these matter between the accesses.
define void @group_harmless(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_harmless(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  %known = icmp ult i64 %i, 1000
  call void @llvm.assume(i1 %known)
  call void @harmless()
  %r = call i32 @only_reads()
  %f = load atomic i32, ptr @flag monotonic, align 4
  %g = atomicrmw add ptr @flag, i32 1 monotonic
  store i8 1, ptr %q1
  ret void
}

; The memory intrinsics are not marked nosync, but do not synchronize.
define void @group_memory_intrinsics(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_memory_intrinsics(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  call void @llvm.memcpy.p0.p0.i64(ptr @to, ptr @from, i64 8, i1 false)
  call void @llvm.memmove.p0.p0.i64(ptr @to, ptr @from, i64 8, i1 false)
  call void @llvm.memset.p0.i64(ptr @to, i8 0, i64 8, i1 false)
  store i8 1, ptr %q1
  ret void
}

; The last access synchronizes, but no access follows it.
define void @group_release_last(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_release_last(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store atomic i8 1, ptr %q1 release,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  store atomic i8 1, ptr %q1 release, align 1
  ret void
}

declare void @unknown() nounwind willreturn
declare ptr @same(ptr returned) nofree nosync nounwind willreturn memory(none)
declare void @harmless() nofree nosync nounwind willreturn
declare i32 @only_reads() nofree nosync nounwind willreturn memory(read)
declare i64 @strlen(ptr) nofree nounwind willreturn memory(argmem: read)
declare i32 @no_memory() nounwind willreturn memory(none)
declare void @llvm.assume(i1)
declare ptr @llvm.ptr.annotation.p0.p0(ptr, ptr, ptr, i32, ptr)
declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)
declare void @llvm.memmove.p0.p0.i64(ptr, ptr, i64, i1)
declare void @llvm.memset.p0.i64(ptr, i8, i64, i1)
declare void @llvm.lifetime.start.p0(ptr)
declare void @llvm.lifetime.end.p0(ptr)

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!2}
!0 = distinct !DICompileUnit(language: DW_LANG_C, file: !1, emissionKind: FullDebug)
!1 = !DIFile(filename: "range.c", directory: "/")
!2 = !{i32 2, !"Debug Info Version", i32 3}
!3 = !DISubroutineType(types: !{})
!4 = distinct !DISubprogram(name: "loop_debug_value", scope: !1, file: !1, line: 1, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!5 = !DILocalVariable(name: "i", scope: !4, file: !1, line: 2, type: !7)
!6 = !DILocation(line: 2, column: 3, scope: !4)
!7 = !DIBasicType(name: "long", size: 64, encoding: DW_ATE_signed)

; The attributes of a callee still count after it has been instrumented itself.
define internal void @instrumented_callee(ptr %p) nofree nosync nounwind willreturn {
; CHECK-LABEL: define internal void @instrumented_callee(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: ret void
  store i8 1, ptr %p
  ret void
}
define void @group_instrumented_callee(ptr %p, ptr %other) {
; CHECK-LABEL: define void @group_instrumented_callee(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %p
; CHECK: call void @instrumented_callee(
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q
; CHECK: ret void
  store i8 1, ptr %p
  call void @instrumented_callee(ptr %other)
  %q = getelementptr i8, ptr %p, i64 8
  store i8 1, ptr %q
  ret void
}
