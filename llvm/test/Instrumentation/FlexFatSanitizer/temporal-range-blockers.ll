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

; The object may be freed during the loop, or between the accesses of the group,
; by the current thread or by one that it synchronizes with. Its bounds are still
; checked once, because they only depend on the address, but each access keeps its
; tag check.
;
; Every report call must be matched by a directive.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

@flag = global i32 0
@callback = global ptr null

declare void @unknown() nounwind willreturn
declare void @may_synchronize() nofree nounwind willreturn
declare void @may_free() nosync nounwind willreturn
declare void @may_not_return()
declare i32 @may_wait() nofree nounwind willreturn memory(read)
declare i64 @strlen(ptr) nofree nounwind willreturn memory(argmem: read)
declare void @free(ptr) nounwind willreturn
declare ptr @realloc(ptr, i64) nounwind willreturn
declare void @_ZdlPv(ptr) nounwind willreturn
declare i32 @__gxx_personality_v0(...)

define void @loop_unknown(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_unknown(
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

define void @loop_nofree_only(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_nofree_only(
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
  call void @may_synchronize()
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_nosync_only(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_nosync_only(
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
  call void @may_free()
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_indirect(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_indirect(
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
  %f = load ptr, ptr @callback
  call void %f() nounwind willreturn
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_free(ptr %p, ptr %o, i32 %n) {
; CHECK-LABEL: define void @loop_free(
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
  call void @free(ptr %o)
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_realloc(ptr %p, ptr %o, i32 %n) {
; CHECK-LABEL: define void @loop_realloc(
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
  %new = call ptr @realloc(ptr %o, i64 100)
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_delete(ptr %p, ptr %o, i32 %n) {
; CHECK-LABEL: define void @loop_delete(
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
  call void @_ZdlPv(ptr %o)
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_asm(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_asm(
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
  call void asm sideeffect "", ""() nounwind willreturn
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_fence(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_fence(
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
  fence acquire
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_acquire_load(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_acquire_load(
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
  %f = load atomic i32, ptr @flag acquire, align 4
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_release_store(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_release_store(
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
  store atomic i32 1, ptr @flag release, align 4
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_acquire_rmw(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_acquire_rmw(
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
  %f = atomicrmw add ptr @flag, i32 1 acquire
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @loop_seq_cst_cmpxchg(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_seq_cst_cmpxchg(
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
  %f = cmpxchg ptr @flag, i32 0, i32 1 seq_cst monotonic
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

define void @loop_fence_last(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_fence_last(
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
  fence acquire
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

; The call may free either object.
define void @loop_two_objects(ptr %p, ptr %s, i32 %n) {
; CHECK-LABEL: define void @loop_two_objects(
; ON: call void @__flexfat_report_oob(
; ON: call void @__flexfat_report_oob(
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: call void @unknown()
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
  store i8 %v, ptr %q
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

; Nothing can be checked early if the loop may end in the middle of an iteration.
; A function that only reads can still wait for a thread that frees the object.
define void @loop_may_wait(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_may_wait(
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
  %r = call i32 @may_wait()
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @group_may_wait(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_may_wait(
; CHECK: call void @__flexfat_report_oob(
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

; This may not be the library function.
define void @loop_nobuiltin(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_nobuiltin(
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
  %r = call i64 @strlen(ptr @flag) nobuiltin
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @group_nobuiltin(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_nobuiltin(
; CHECK: call void @__flexfat_report_oob(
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

define void @loop_may_not_return(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop_may_not_return(
; CHECK: {{^}}loop:
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: call void @may_not_return()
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
  call void @may_not_return()
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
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

define void @group_indirect(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_indirect(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  %f = load ptr, ptr @callback
  call void %f() nounwind willreturn
  store i8 1, ptr %q1
  ret void
}

define void @group_free(ptr %p, ptr %o, i64 %i) {
; CHECK-LABEL: define void @group_free(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  call void @free(ptr %o)
  store i8 1, ptr %q1
  ret void
}

define void @group_realloc(ptr %p, ptr %o, i64 %i) {
; CHECK-LABEL: define void @group_realloc(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  %new = call ptr @realloc(ptr %o, i64 100)
  store i8 1, ptr %q1
  ret void
}

define void @group_delete(ptr %p, ptr %o, i64 %i) {
; CHECK-LABEL: define void @group_delete(
; CHECK: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 %i
  %q1 = getelementptr i8, ptr %q, i64 1
  %v = load i8, ptr %q
  call void @_ZdlPv(ptr %o)
  store i8 1, ptr %q1
  ret void
}

define void @group_asm(ptr %p, i64 %i) {
; CHECK-LABEL: define void @group_asm(
; CHECK: call void @__flexfat_report_oob(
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
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}})
; CHECK: load i8, ptr %q,
; OFF: call void @__flexfat_report_oob(
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}})
; CHECK: store i8 1, ptr %q1,
; CHECK: call void @__flexfat_report_oob(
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
