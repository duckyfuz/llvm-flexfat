; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s -o %t.once
; RUN: FileCheck %s --input-file=%t.once --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_'
; RUN: opt -passes='flexfat<tbi=last-byte>,flexfat<tbi=last-byte>,verify' -S %s | diff %t.once -
; RUN: opt -passes='flexfat<tbi=last-byte;no-loop-range-checks>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,OFF --implicit-check-not='call void @__flexfat_report_'
; RUN: opt -passes='flexfat<tbi=prior-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_'
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_' %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_' %}

; Temporal modes also check the accesses of a loop or of a group once. If nothing
; can free the object in between, this holds for the tag too.
;
; Every report call must be matched by a directive.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

@flag = global i32 0
@from = global [8 x i8] zeroinitializer
@to = global [8 x i8] zeroinitializer

; The address does not change.
define void @same_address(ptr %p, i32 %n) {
; CHECK-LABEL: define void @same_address(
; ON: call void @__flexfat_report_oob(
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

; The store is first in the function, but the load is first in the loop.
define void @block_order(ptr %p, i32 %n) {
; CHECK-LABEL: define void @block_order(
; ON: call void @__flexfat_report_oob(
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

; An access of no bytes has no tag check, and is never the one to report.
define void @group_zero_size(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_zero_size(
; CHECK: call void @__flexfat_report_oob(
; CHECK: store {} zeroinitializer, ptr %q,
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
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

; Library functions that only read do not wait, but are not marked nosync.
define void @loop_strlen(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_strlen(
; ON: call void @__flexfat_report_oob(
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

; Calls before the first and after the last access do not matter.
define void @group_blockers_outside(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_blockers_outside(
; CHECK: call void @unknown()
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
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
define void @group_harmless(ptr %p, i64 %i) !dbg !4 {
; CHECK-LABEL: define void @group_harmless(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %local = alloca i32
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  %known = icmp ult i64 %i, 1000
  call void @llvm.assume(i1 %known)
  call void @harmless()
  call void @llvm.lifetime.start.p0(ptr %local)
  call void @llvm.lifetime.end.p0(ptr %local)
  call void @llvm.memcpy.p0.p0.i64(ptr @to, ptr @from, i64 8, i1 false)
  call void @llvm.memmove.p0.p0.i64(ptr @to, ptr @from, i64 8, i1 false)
  call void @llvm.memset.p0.i64(ptr @to, i8 0, i64 8, i1 false)
  %len = call i64 @strlen(ptr @flag)
  %none = call i32 @no_memory()
  store atomic i32 1, ptr @flag monotonic, align 4
  %x = cmpxchg ptr @flag, i32 0, i32 1 monotonic monotonic
    #dbg_value(i64 %i, !5, !DIExpression(), !6)
  %r = call i32 @only_reads()
  %f = load atomic i32, ptr @flag monotonic, align 4
  %g = atomicrmw add ptr @flag, i32 1 monotonic
  store i8 1, ptr %q1
  ret void, !dbg !6
}

; The last access synchronizes, but no access follows it.
define void @group_release_last(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_release_last(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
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

define void @loop_unknown(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_unknown(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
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
  call void @unknown()
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The call comes before the accesses of the next iteration.
define void @loop_unknown_last(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_unknown_last(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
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
  call void @unknown()
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The call might never happen.
define void @loop_conditional_call(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_conditional_call(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: {{^}}then:
; CHECK: call void @unknown()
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
  call void @unknown()
  br label %latch
latch:
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @group_may_wait(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_may_wait(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  %r = call i32 @may_wait()
  store i8 1, ptr %q1
  ret void
}

define void @group_nobuiltin(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_nobuiltin(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  %r = call i64 @strlen(ptr @flag) nobuiltin
  store i8 1, ptr %q1
  ret void
}

define void @loop_invoke(ptr %p, i32 %n) personality ptr @__gxx_personality_v0 {
; CHECK-LABEL: define void @loop_invoke(
; CHECK: {{^}}loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: invoke void @may_not_return()
; CHECK: {{^}}latch:
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: {{^}}exit:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %latch ]
  %q = getelementptr i8, ptr %p, i64 %i
  %v = load i8, ptr %q
  invoke void @may_not_return() to label %latch unwind label %unwind
latch:
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
unwind:
  %landing = landingpad { ptr, i32 } cleanup
  resume { ptr, i32 } %landing
}

define void @group_unknown(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_unknown(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  call void @unknown()
  store i8 1, ptr %q1
  ret void
}

define void @group_nofree_only(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_nofree_only(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  call void @may_synchronize()
  store i8 1, ptr %q1
  ret void
}

define void @group_nosync_only(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_nosync_only(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  call void @may_free()
  store i8 1, ptr %q1
  ret void
}

define void @group_asm(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_asm(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  call void asm sideeffect "", ""() nounwind willreturn
  store i8 1, ptr %q1
  ret void
}

define void @group_fence(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_fence(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  fence acquire
  store i8 1, ptr %q1
  ret void
}

define void @group_acquire_load(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_acquire_load(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  %f = load atomic i32, ptr @flag acquire, align 4
  store i8 1, ptr %q1
  ret void
}

define void @group_release_store(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_release_store(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  store atomic i32 1, ptr @flag release, align 4
  store i8 1, ptr %q1
  ret void
}

define void @group_acquire_rmw(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_acquire_rmw(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  %f = atomicrmw add ptr @flag, i32 1 acquire
  store i8 1, ptr %q1
  ret void
}

define void @group_seq_cst_cmpxchg(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_seq_cst_cmpxchg(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  %f = cmpxchg ptr @flag, i32 0, i32 1 seq_cst monotonic
  store i8 1, ptr %q1
  ret void
}

; One blocker anywhere is enough for every access to keep its tag check.
define void @group_blocked_late(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_blocked_late(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: call void @unknown()
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 2, ptr %q2,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  store i8 1, ptr %q1
  call void @unknown()
  %q2 = getelementptr i8, ptr %q, i64 2
  store i8 2, ptr %q2
  ret void
}

; Only the object with accesses on both sides of the call is affected.
define void @group_one_blocked(ptr %p, ptr %o, i64 %i) {
; CHECK-LABEL: define void @group_one_blocked(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 2, i32 0, i32 {{.*}})
; CHECK: load i16, ptr %r,
; CHECK: call void @unknown()
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 2, i32 1, i32 {{.*}})
; CHECK: store i16 1, ptr %r2,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  store i8 1, ptr %q1
  %r = getelementptr i8, ptr %o, i64 %i
  %r2 = getelementptr i8, ptr %r, i64 2
  %w = load i16, ptr %r
  call void @unknown()
  store i16 1, ptr %r2
  ret void
}

; The first access itself is the one that synchronizes.
define void @group_acquire_member(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_acquire_member(
; CHECK: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load atomic i8, ptr %q acquire,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load atomic i8, ptr %q acquire, align 1
  store i8 1, ptr %q1
  ret void
}

declare i32 @may_wait() nofree nounwind willreturn memory(read)
declare void @may_synchronize() nofree nounwind willreturn
declare void @may_free() nosync nounwind willreturn
declare void @may_not_return()
declare i32 @__gxx_personality_v0(...)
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
!4 = distinct !DISubprogram(name: "group_harmless", scope: !1, file: !1, line: 1, type: !3, unit: !0, spFlags: DISPFlagDefinition)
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
; ON: call void @__flexfat_report_oob(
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
