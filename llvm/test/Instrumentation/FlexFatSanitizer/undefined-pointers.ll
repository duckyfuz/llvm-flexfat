; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s
; RUN: opt -passes='flexfat<whole-access>,verify' -S %s | FileCheck %s

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

@value = global i8 0
@slot = global ptr null

define void @phi(ptr %slot, ptr %input, i1 %update, i32 %count) {
; CHECK-LABEL: @phi(
; CHECK: phi i1 [ false, [[PREHEADER:%[^ ]+]] ],
; CHECK: phi ptr [ null, [[PREHEADER]] ],
; CHECK: br i1 %flexfat.escape.defined, label {{.*}}, label {{.*}}
; CHECK: call void @__flexfat_report_oob
; CHECK: store ptr %p, ptr %slot
entry:
  %defined = getelementptr i8, ptr %input, i64 1
  br label %loop
loop:
  %p = phi ptr [ undef, %entry ], [ %next, %loop ]
  %n = phi i32 [ 0, %entry ], [ %inc, %loop ]
  store ptr %p, ptr %slot
  %next = select i1 %update, ptr %defined, ptr %p
  %inc = add i32 %n, 1
  %again = icmp ult i32 %inc, %count
  br i1 %again, label %loop, label %exit
exit:
  ret void
}

define void @select(ptr %slot, ptr %input, i1 %take) {
; CHECK-LABEL: @select(
; CHECK: [[COND:%[^ ]+]] = freeze i1 %take
; CHECK: select i1 [[COND]], ptr null, ptr %q
; CHECK: select i1 [[COND]], i1 false, i1 true
; CHECK: call void @__flexfat_report_oob
; CHECK: store ptr %p, ptr %slot
  %q = getelementptr i8, ptr %input, i64 1
  %p = select i1 %take, ptr poison, ptr %q
  store ptr %p, ptr %slot
  ret void
}

define void @select_global(i1 %take) {
; CHECK-LABEL: @select_global(
; CHECK: [[COND:%[^ ]+]] = freeze i1 %take
; CHECK: %flexfat.escape.pointer = select i1 [[COND]], ptr null, ptr @value
; CHECK: %flexfat.escape.defined = select i1 [[COND]], i1 false, i1 true
; CHECK: br i1 %flexfat.escape.defined,
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: store ptr %p, ptr @slot, align 8
; CHECK: ret void
  %p = select i1 %take, ptr undef, ptr @value
  store ptr %p, ptr @slot
  ret void
}

define void @select_poison_condition(ptr %input) {
; CHECK-LABEL: @select_poison_condition(
; CHECK: %p = select i1 poison, ptr undef, ptr %q
; CHECK: [[COND:%[^ ]+]] = freeze i1 poison
; CHECK: [[SAFE:%[^ ]+]] = select i1 [[COND]], ptr null, ptr %q
; CHECK: ptrtoint ptr [[SAFE]] to i64
; CHECK: [[DEFINED:%[^ ]+]] = select i1 [[COND]], i1 false, i1 true
; CHECK: br i1 [[DEFINED]],
; CHECK: call void @__flexfat_report_oob
; CHECK: store ptr %p, ptr @slot
  %q = getelementptr i8, ptr %input, i64 1
  %p = select i1 poison, ptr undef, ptr %q
  store ptr %p, ptr @slot
  ret void
}

define void @derived_from_phi(ptr %slot, ptr %input, i1 %take, i64 %offset) {
; CHECK-LABEL: @derived_from_phi(
; CHECK: [[SOURCE_BASE:%flexfat.base[^ ]*]] = phi ptr [ null, %undefined ], [ {{%[^ ]+}}, %defined ]
; CHECK: %flexfat.escape.derived = getelementptr i8, ptr %flexfat.escape.pointer, i64 %offset
; CHECK: [[SAFE:%[^ ]+]] = select i1 %flexfat.escape.defined, ptr %flexfat.escape.derived, ptr null
; CHECK-NOT: ptrtoint ptr [[SAFE]]
; CHECK: br i1 %flexfat.escape.defined,
; CHECK: [[PTR_INT:%[^ ]+]] = ptrtoint ptr [[SAFE]] to i64
; CHECK-NEXT: [[BASE_INT:%[^ ]+]] = ptrtoint ptr [[SOURCE_BASE]] to i64
; CHECK-NEXT: [[DIFF:%[^ ]+]] = sub i64 [[PTR_INT]], [[BASE_INT]]
; CHECK-NEXT: icmp uge i64 [[DIFF]],
; CHECK: call void @__flexfat_report_oob(i64 [[PTR_INT]], i64 [[BASE_INT]],
; CHECK: store ptr %q, ptr %slot
entry:
  br i1 %take, label %undefined, label %defined
undefined:
  br label %join
defined:
  br label %join
join:
  %p = phi ptr [ undef, %undefined ], [ %input, %defined ]
  %q = getelementptr inbounds i8, ptr %p, i64 %offset
  store ptr %q, ptr %slot
  ret void
}

define void @derived_from_undef(i64 %offset) {
; CHECK-LABEL: @derived_from_undef(
; CHECK: %flexfat.escape.derived = getelementptr i8, ptr null, i64 %offset
; CHECK: %flexfat.escape.pointer = select i1 false, ptr %flexfat.escape.derived, ptr null
; CHECK-NOT: call void @__flexfat_report_oob
; CHECK: store ptr %p, ptr @slot, align 8
; CHECK: ret void
  %p = getelementptr i8, ptr undef, i64 %offset
  store ptr %p, ptr @slot
  ret void
}

define void @freeze(ptr %slot, ptr %input, i1 %take) {
; CHECK-LABEL: @freeze(
; CHECK: ptrtoint ptr %p to i64
; CHECK: call void @__flexfat_report_oob
; CHECK: store ptr %p, ptr %slot
  %q = getelementptr i8, ptr %input, i64 1
  %maybe = select i1 %take, ptr undef, ptr %q
  %p = freeze ptr %maybe
  store ptr %p, ptr %slot
  ret void
}

define void @undef_to_unknown_address(ptr %input) {
; CHECK-LABEL: @undef_to_unknown_address(
; CHECK: call void @__flexfat_report_oob
; CHECK: store ptr undef, ptr %dest
  %dest = getelementptr i8, ptr %input, i64 16
  store ptr undef, ptr %dest
  ret void
}
