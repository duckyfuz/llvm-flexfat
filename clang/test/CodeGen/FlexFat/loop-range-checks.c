// REQUIRES: aarch64-registered-target
// Loops are checked once, before they start, unless this is disabled.
// temporal-range-checks.c has more about temporal modes.
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -O1 -emit-llvm -o - %s | FileCheck %s --check-prefix=ON
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-loop-range-checks -O1 -emit-llvm -o - %s | FileCheck %s --check-prefix=ON
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fno-sanitize-flexfat-loop-range-checks -O1 -emit-llvm -o - %s | FileCheck %s --check-prefix=OFF
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte -O1 -emit-llvm -o - %s | FileCheck %s --check-prefix=ON
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -O0 -emit-llvm -o - %s | FileCheck %s --check-prefix=OFF

// ON-LABEL: define {{.*}} @increment(
// ON: flexfat.loop
// OFF-LABEL: define {{.*}} @increment(
// OFF-NOT: flexfat.loop
// OFF: call void @__flexfat_report_oob
// OFF-NOT: flexfat.loop
void increment(int *p, int n) {
  for (int i = 0; i < n; i++)
    p[i] += 1;
}
