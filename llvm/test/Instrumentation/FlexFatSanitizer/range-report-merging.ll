; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON
; RUN: opt -passes='flexfat<no-loop-range-checks>,verify' -S %s | FileCheck %s --check-prefixes=CHECK --implicit-check-not=nomerge
; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON,TBI
; RUN: opt -passes='flexfat<tbi=last-byte;no-loop-range-checks>,verify' -S %s | FileCheck %s --check-prefixes=CHECK --implicit-check-not=nomerge

; Merged report calls would lose their locations, so those of range checks are
; kept apart. Those of single accesses are not.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

define void @loop(ptr %p, i32 %n) {
; CHECK-LABEL: define void @loop(
; ON: call void @__flexfat_report_oob({{.*}}) [[NOMERGE:#[0-9]+]]
; TBI: call void @__flexfat_report_temporal_v3({{.*}}) [[NOMERGE]]
; ON: {{^}}loop:
; CHECK: ret void
entry:
  %count = zext i32 %n to i64
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ]
  %q = getelementptr i8, ptr %p, i64 %i
  store i8 1, ptr %q
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %exit
exit:
  ret void
}

define void @group(ptr %p) {
; CHECK-LABEL: define void @group(
; ON: call void @__flexfat_report_oob({{.*}}) [[NOMERGE]]
; TBI: call void @__flexfat_report_temporal_v3({{.*}}) [[NOMERGE]]
; CHECK: ret void
  %q = getelementptr i8, ptr %p, i64 1
  store i8 1, ptr %p
  store i8 1, ptr %q
  ret void
}

define void @single(ptr %p) {
; CHECK-LABEL: define void @single(
; CHECK: call void @__flexfat_report_oob({{[^#]*$}}
; CHECK: ret void
  store i8 1, ptr %p
  ret void
}

; ON: attributes [[NOMERGE]] = { nomerge }
