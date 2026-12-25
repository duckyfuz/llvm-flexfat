// REQUIRES: aarch64-registered-target
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=off -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,OFF
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,TBI,LAST
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=prior-byte -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,TBI,PRIOR
// RUN: %if !flexfat-custom-config %{ %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=shadow -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,TBI,SHADOW %}
// RUN: %if !flexfat-custom-config %{ %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=packed-shadow -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,TBI,PACKED %}
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=off -O2 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,OFF
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte -O2 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,TBI,LAST
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=prior-byte -O2 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,TBI,PRIOR
// RUN: %if !flexfat-custom-config %{ %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=shadow -O2 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,TBI,SHADOW %}
// RUN: %if !flexfat-custom-config %{ %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=packed-shadow -O2 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,TBI,PACKED %}
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-check-whole-access -O0 -emit-llvm -o - %s | FileCheck %s --check-prefix=WHOLE

// OFF-NOT: __flexfat_report_temporal
// OFF-NOT: __flexfat_tbi_abi

// CHECK-LABEL: define {{.*}} @checked(
// CHECK: call void @__flexfat_report_oob
// TBI: load i8
// TBI: call void @__flexfat_report_temporal_v3
// CHECK: load volatile i32
// WHOLE-LABEL: define {{.*}} @checked(
// WHOLE: icmp ugt i64 4,
int checked(volatile int *p) { return *p; }

// CHECK-LABEL: define {{.*}} @excluded(
// CHECK-NOT: call void @__flexfat
// CHECK: ret i32
__attribute__((no_sanitize("flexfat"))) int excluded(int *p) { return *p; }

// CHECK-LABEL: define {{.*}} @disabled(
// CHECK-NOT: call void @__flexfat
// CHECK: ret i32
__attribute__((disable_sanitizer_instrumentation)) int disabled(int *p) {
  return *p;
}

// LAST: call void @__flexfat_tbi_abi_last_byte_{{pow2|custom}}_v2()
// PRIOR: call void @__flexfat_tbi_abi_prior_byte_{{pow2|custom}}_v3()
// SHADOW: call void @__flexfat_tbi_abi_v7()
// PACKED: call void @__flexfat_tbi_abi_packed_shadow_pow2_v1()
