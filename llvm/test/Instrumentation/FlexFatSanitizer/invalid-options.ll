; RUN: not opt -passes='flexfat<unknown>' -disable-output %s 2>&1 | FileCheck %s --check-prefix=PARAMETER
; RUN: not opt -passes='flexfat<tbi=unknown>' -disable-output %s 2>&1 | FileCheck %s --check-prefix=PARAMETER
; PARAMETER: invalid FlexFatSanitizer pass parameter

; RUN: not --crash opt -mtriple=x86_64-linux-gnu -passes='flexfat<tbi=last-byte>' -disable-output %s 2>&1 | FileCheck %s --check-prefix=TARGET
; TARGET: FlexFat TBI requires little-endian Linux AArch64 with 64-bit pointers

; RUN: not --crash opt -mtriple=aarch64-linux-gnu -passes='flexfat<right-align>' -disable-output %s 2>&1 | FileCheck %s --check-prefix=RIGHT-ALIGN
; RIGHT-ALIGN: FlexFat right-align mode does not support AArch64

; RUN: %if flexfat-custom-config %{ not opt -mtriple=aarch64-linux-gnu -passes='flexfat<tbi=shadow>' -disable-output %s 2>&1 | FileCheck %s --check-prefix=SHADOW %}
; RUN: %if flexfat-custom-config %{ not opt -mtriple=aarch64-linux-gnu -passes='flexfat<tbi=packed-shadow>' -disable-output %s 2>&1 | FileCheck %s --check-prefix=SHADOW %}
; SHADOW: FlexFat TBI {{(packed-)?}}shadow storage requires a POW2 build
