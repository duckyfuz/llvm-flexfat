; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,LAST,%if flexfat-custom-config %{CUSTOM%} %else %{POW2%}
; RUN: opt -passes='flexfat<tbi=prior-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,PRIOR,%if flexfat-custom-config %{CUSTOM%} %else %{POW2%}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,POW2,SHADOW %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,POW2,PACKED %}

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

declare void @may_free(ptr)

define i8 @metadata_address(ptr %p) {
; CHECK-LABEL: @metadata_address(
; CUSTOM: mul i128
; CUSTOM: %flexfat.slot = sub i64
; CUSTOM: %flexfat.slot.valid = or i1
; POW2-NOT: %flexfat.slot.valid
; LAST: %flexfat.metadata.address = add i64 %flexfat.base.int
; LAST: select i1 {{.*}}@__flexfat_tbi_zero_sentinel
; PRIOR: %flexfat.metadata.address = sub i64 %flexfat.base.int{{[0-9]*}}, 1
; PRIOR: select i1 {{.*}}@__flexfat_tbi_zero_sentinel
; SHADOW: lshr i64 {{.*}}, 4
; SHADOW: %flexfat.metadata = inttoptr
; PACKED: and i64 {{.*}}, 4294967295
; PACKED: sub i64 {{.*}}, 8589934592
; PACKED: ashr i64
; PACKED: select i1 {{.*}}, i64 {{.*}}, i64 0
; PACKED: %flexfat.metadata = getelementptr i8, ptr inttoptr (i64 35184372088832 to ptr), i64
; CHECK: %flexfat.generation = load i8, ptr %flexfat.metadata, align 1
; CUSTOM: and i1 %flexfat.slot.valid,
; CHECK: ret i8
  %v = load i8, ptr %p
  ret i8 %v
}

define i8 @reused_address(ptr %p, i64 %n) {
; CHECK-LABEL: @reused_address(
; CHECK: %flexfat.metadata = {{inttoptr|getelementptr}}
; CHECK-NOT: mul i128
; CHECK: load i8, ptr %flexfat.metadata
; CHECK: load volatile i8, ptr %q
; CHECK: call void @may_free
; CHECK-NOT: mul i128
; CHECK: load i8, ptr %flexfat.metadata
; CHECK: load volatile i8, ptr %q
  %q = getelementptr i8, ptr %p, i64 %n
  %a = load volatile i8, ptr %q
  call void @may_free(ptr %p)
  %b = load volatile i8, ptr %q
  %sum = add i8 %a, %b
  ret i8 %sum
}

define i8 @loop(ptr %p, i1 %again) {
; CHECK-LABEL: @loop(
; CHECK: %flexfat.metadata = {{inttoptr|getelementptr}}
; CHECK: body:
; CHECK-NOT: load i64
; CHECK: load i8, ptr %flexfat.metadata
; CHECK: load volatile i8, ptr %p
; CHECK: br i1 %again, label %body
entry:
  br label %body
body:
  %v = load volatile i8, ptr %p
  br i1 %again, label %body, label %exit
exit:
  ret i8 %v
}

declare void @may_throw()
declare i32 @__gxx_personality_v0(...)

; Geometry for a PHI in a landing-pad block must follow the landingpad.
define void @landing_pad_phi(ptr %a, ptr %b) personality ptr @__gxx_personality_v0 {
; CHECK-LABEL: @landing_pad_phi(
; CHECK: unwind:
; CHECK-NEXT: %p = phi ptr
; CHECK-NEXT: %flexfat.base = phi ptr
; CHECK-NOT: %flexfat.root.int
; CHECK: %landing = landingpad { ptr, i32 }
; CHECK-NEXT: cleanup
; CHECK-NEXT: %flexfat.root.int{{[0-9]*}} = ptrtoint ptr
; CHECK: %flexfat.generation = load i8, ptr %flexfat.metadata
; CHECK: store i8 0, ptr %p
; CHECK: resume { ptr, i32 } %landing
entry:
  invoke void @may_throw() to label %next unwind label %unwind

next:
  invoke void @may_throw() to label %done unwind label %unwind

done:
  ret void

unwind:
  %p = phi ptr [ %a, %entry ], [ %b, %next ]
  %landing = landingpad { ptr, i32 } cleanup
  store i8 0, ptr %p
  resume { ptr, i32 } %landing
}
