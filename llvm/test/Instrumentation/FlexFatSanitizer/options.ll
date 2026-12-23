; INVALID: invalid FlexFatSanitizer pass parameter
; RUN: opt -passes='flexfat<tbi=last-byte;tbi=off;whole-access;no-whole-access>' -S %s | FileCheck %s --check-prefix=OFF
; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s --check-prefix=ORDINARY
; RUN: not opt -passes='flexfat<tbi=invalid>' -disable-output %s 2>&1 | FileCheck %s --check-prefix=INVALID
; OFF-NOT: __flexfat_report_temporal
; ORDINARY: load i8, ptr
; ORDINARY-NOT: load atomic
; ORDINARY: call void @__flexfat_report_temporal_v3

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

define i32 @read(ptr %p) {
  %v = load volatile i32, ptr %p
  ret i32 %v
}
