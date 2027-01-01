; REQUIRES: aarch64-registered-target
; RUN: opt -passes='flexfat<tbi=last-byte>,default<O2>,verify' -S %s | llc -mtriple=aarch64-linux-gnu -o - | FileCheck %s --implicit-check-not='udiv' --implicit-check-not='sdiv' --implicit-check-not='__flexfat_check_temporal'
; RUN: opt -passes='flexfat<tbi=prior-byte>,default<O2>,verify' -S %s | llc -mtriple=aarch64-linux-gnu -o - | FileCheck %s --implicit-check-not='udiv' --implicit-check-not='sdiv' --implicit-check-not='__flexfat_check_temporal'
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow>,default<O2>,verify' -S %s | llc -mtriple=aarch64-linux-gnu -o - | FileCheck %s --implicit-check-not='udiv' --implicit-check-not='sdiv' --implicit-check-not='__flexfat_check_temporal' %}
; RUN: %if flexfat-custom-config %{ opt -passes='flexfat<tbi=last-byte>,default<O2>' -S %s | llc -mtriple=aarch64-linux-gnu -o - | FileCheck %s --check-prefix=CUSTOM %}

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

; One branch for the bounds and one for the tag, and no call before the access.
define i8 @read_byte(ptr %p) {
; CHECK-LABEL: read_byte:
; CHECK-NOT: bl{{[ \t]}}
; CHECK-NOT: {{^[ \t]*(b\.[a-z]+|cbn?z|tbn?z)}}
; CHECK: {{b\.h[is]}}
; CHECK-NOT: bl{{[ \t]}}
; CHECK-NOT: {{^[ \t]*(b\.[a-z]+|cbn?z|tbn?z)}}
; CHECK: ldrb
; CHECK-NOT: bl{{[ \t]}}
; CHECK-NOT: {{^[ \t]*(b\.[a-z]+|cbn?z|tbn?z)}}
; CHECK: {{b\.(eq|ne|lo|ls)|tbn?z}}
; CHECK-NOT: {{^[ \t]*(b\.[a-z]+|cbn?z|tbn?z)}}
; CHECK: ldrb w0, [x0]
; CHECK: ret
; CHECK: bl __flexfat_report_temporal_v3
; CUSTOM-LABEL: read_byte:
; CUSTOM: umulh
  %v = load volatile i8, ptr %p
  ret i8 %v
}
