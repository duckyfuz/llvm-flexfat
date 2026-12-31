// REQUIRES: aarch64-registered-target
// Temporal modes check the bounds of a loop once, and its tag as well unless
// the loop can free the object.
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte -O1 -emit-llvm -o - %s | FileCheck %s --check-prefix=ON --implicit-check-not='call void @__flexfat_report_'
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte -O2 -fno-vectorize -emit-llvm -o - %s | FileCheck %s --check-prefix=ON --implicit-check-not='call void @__flexfat_report_'
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte -fno-sanitize-flexfat-loop-range-checks -O1 -emit-llvm -o - %s | FileCheck %s --check-prefix=OFF --implicit-check-not=flexfat.loop
// RUN: %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte -O0 -emit-llvm -o - %s | FileCheck %s --check-prefix=OFF --implicit-check-not=flexfat.loop

void free(void *);

// ON-LABEL: define {{.*}} @sum(
// ON: call void @__flexfat_report_oob
// ON: call void @__flexfat_report_temporal_v3
// ON: {{^}}for.body:
// ON: ret i32
// OFF-LABEL: define {{.*}} @sum(
// OFF: call void @__flexfat_report_oob
// OFF: call void @__flexfat_report_temporal_v3
// OFF: ret i32
int sum(int *p, int n) {
  int result = 0;
  for (int i = 0; i < n; i++)
    result = result * 3 + p[i];
  return result;
}

// ON-LABEL: define {{.*}} @sum_and_free(
// ON: call void @__flexfat_report_oob
// ON: {{^}}for.body:
// ON: call void @__flexfat_report_temporal_v3
// ON: ret i32
// OFF-LABEL: define {{.*}} @sum_and_free(
// OFF: call void @__flexfat_report_oob
// OFF: call void @__flexfat_report_temporal_v3
// OFF: ret i32
int sum_and_free(int *p, int n, void *other) {
  int result = 0;
  for (int i = 0; i < n; i++) {
    result = result * 3 + p[i];
    if (i == 5)
      free(other);
  }
  return result;
}
