// RUN: %if x86-registered-target %{ %clang_cc1 -triple x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -O0 -emit-llvm -o - %s | FileCheck %s --check-prefix=RIGHT --implicit-check-not='@__flexfat_report_oob(' %}
// RUN: %if x86-registered-target %{ %clang_cc1 -triple x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -O2 -emit-llvm -o - %s | FileCheck %s --check-prefix=REPORT --implicit-check-not='@__flexfat_report_oob(' %}
// RUN: %if x86-registered-target %{ %clang_cc1 -triple x86_64-linux-gnu -fsanitize=flexfat -O0 -emit-llvm -o - %s | FileCheck %s --check-prefix=DEFAULT --implicit-check-not=right_align %}
// RUN: %if x86-registered-target %{ %clang_cc1 -triple x86_64-linux-gnu -fsanitize=flexfat -O2 -emit-llvm -o - %s | FileCheck %s --check-prefix=DEFAULT-REPORT --implicit-check-not=right_align %}

void *malloc(__SIZE_TYPE__);

// RIGHT-LABEL: define {{.*}} @read_allocation(
// RIGHT: [[P:%.*]] = call {{.*}}ptr @malloc(i64 noundef 64)
// RIGHT-NEXT: %flexfat.root.int = ptrtoint ptr [[P]] to i64
// RIGHT: ptrtoint ptr %flexfat.base to i64
// RIGHT: call void @__flexfat_report_oob_right_align(
// REPORT-LABEL: define {{.*}} @read_allocation(
// REPORT: call void @__flexfat_report_oob_right_align(
// DEFAULT-LABEL: define {{.*}} @read_allocation(
// DEFAULT: [[P:%.*]] = call {{.*}}ptr @malloc(i64 noundef 64)
// DEFAULT-NOT: %flexfat.root.int = ptrtoint ptr [[P]]
// DEFAULT: call void @__flexfat_report_oob(
// DEFAULT-REPORT-LABEL: define {{.*}} @read_allocation(
// DEFAULT-REPORT: call void @__flexfat_report_oob(
char read_allocation(long i) { return ((volatile char *)malloc(64))[i]; }
