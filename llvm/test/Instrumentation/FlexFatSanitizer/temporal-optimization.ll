; RUN: opt -passes='flexfat<tbi=last-byte;no-loop-range-checks>,function(early-cse<memssa>,instcombine<no-verify-fixpoint>,simplifycfg),verify' -S %s | FileCheck %s
; RUN: opt -passes='flexfat<tbi=last-byte;no-loop-range-checks>,default<O2>,flexfat<tbi=last-byte;no-loop-range-checks>,verify' -S %s | FileCheck %s
; RUN: opt -passes='flexfat<tbi=prior-byte;no-loop-range-checks>,function(early-cse<memssa>,instcombine<no-verify-fixpoint>,simplifycfg),verify' -S %s | FileCheck %s
; RUN: opt -passes='flexfat<tbi=prior-byte;no-loop-range-checks>,default<O2>,flexfat<tbi=prior-byte;no-loop-range-checks>,verify' -S %s | FileCheck %s
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow;no-loop-range-checks>,function(early-cse<memssa>,instcombine<no-verify-fixpoint>,simplifycfg),verify' -S %s | FileCheck %s %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow;no-loop-range-checks>,default<O2>,flexfat<tbi=shadow;no-loop-range-checks>,verify' -S %s | FileCheck %s %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow;no-loop-range-checks>,function(early-cse<memssa>,instcombine<no-verify-fixpoint>,simplifycfg),verify' -S %s | FileCheck %s %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow;no-loop-range-checks>,default<O2>,flexfat<tbi=packed-shadow;no-loop-range-checks>,verify' -S %s | FileCheck %s %}

; Later passes may merge the tag checks of single accesses, but only if nothing in
; between can change the generation. A store can, because some generations are in
; the slot. Range checks are off because they merge tag checks themselves.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

declare void @may_free(ptr)

define i8 @adjacent_accesses(ptr %p) {
; CHECK-LABEL: @adjacent_accesses(
; CHECK: load i8, ptr {{.*}}, align 1
; CHECK: load volatile i8, ptr %p
; CHECK-NOT: load i8
; CHECK: load volatile i8, ptr %p
; CHECK-NOT: load i8
; CHECK: ret i8
  %a = load volatile i8, ptr %p
  %b = load volatile i8, ptr %p
  %sum = add i8 %a, %b
  ret i8 %sum
}

define i8 @intervening_call(ptr %p) {
; CHECK-LABEL: @intervening_call(
; CHECK: load i8, ptr {{.*}}, align 1
; CHECK: load volatile i8, ptr %p
; CHECK: call void @may_free
; CHECK: load i8, ptr {{.*}}, align 1
; CHECK: load volatile i8, ptr %p
; CHECK: ret i8
  %a = load volatile i8, ptr %p
  call void @may_free(ptr %p)
  %b = load volatile i8, ptr %p
  %sum = add i8 %a, %b
  ret i8 %sum
}

define i8 @intervening_store(ptr %p, ptr %other) {
; CHECK-LABEL: @intervening_store(
; CHECK: load i8, ptr {{.*}}, align 1
; CHECK: load volatile i8, ptr %p
; CHECK: store i8 42
; CHECK: load i8, ptr {{.*}}, align 1
; CHECK: load volatile i8, ptr %p
; CHECK: ret i8
  %a = load volatile i8, ptr %p
  store i8 42, ptr %other, !nosanitize !0
  %b = load volatile i8, ptr %p
  %sum = add i8 %a, %b
  ret i8 %sum
}

define i8 @intervening_fence(ptr %p) {
; CHECK-LABEL: @intervening_fence(
; CHECK: load i8, ptr {{.*}}, align 1
; CHECK: load volatile i8, ptr %p
; CHECK: fence acquire
; CHECK: load i8, ptr {{.*}}, align 1
; CHECK: load volatile i8, ptr %p
; CHECK: ret i8
  %a = load volatile i8, ptr %p
  fence acquire
  %b = load volatile i8, ptr %p
  %sum = add i8 %a, %b
  ret i8 %sum
}

define void @loop(ptr %p, i64 %n) {
; CHECK-LABEL: @loop(
; CHECK: br label %[[BODY:.*]]
; CHECK: [[BODY]]:
; CHECK: load i8, ptr {{.*}}, align 1
; CHECK: store volatile i8 1, ptr %p
; CHECK: br i1
entry:
  br label %body
body:
  %i = phi i64 [ 0, %entry ], [ %next, %body ]
  store volatile i8 1, ptr %p
  %next = add i64 %i, 1
  %more = icmp ult i64 %next, %n
  br i1 %more, label %body, label %exit, !llvm.loop !1
exit:
  ret void
}

!0 = !{}
!1 = distinct !{!1, !2}
!2 = !{!"llvm.loop.unroll.disable"}
