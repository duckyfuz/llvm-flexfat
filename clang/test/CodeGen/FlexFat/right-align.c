// RUN: %if x86-registered-target %{ %clang_cc1 -triple x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -O0 -emit-llvm -o - %s | FileCheck %s --check-prefix=RIGHT --implicit-check-not='@__flexfat_report_oob(' %}
// RUN: %if x86-registered-target %{ %clang_cc1 -triple x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -O2 -emit-llvm -o - %s | FileCheck %s --check-prefix=REPORT --implicit-check-not='@__flexfat_report_oob(' %}
// RUN: %if x86-registered-target %{ %clang_cc1 -triple x86_64-linux-gnu -fsanitize=flexfat -O0 -emit-llvm -o - %s | FileCheck %s --check-prefix=DEFAULT --implicit-check-not=right_align %}
// RUN: %if x86-registered-target %{ %clang_cc1 -triple x86_64-linux-gnu -fsanitize=flexfat -O2 -emit-llvm -o - %s | FileCheck %s --check-prefix=DEFAULT-REPORT --implicit-check-not=right_align %}

// RUN: %if aarch64-registered-target %{ %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -fsanitize-flexfat-tbi=off -O0 -emit-llvm -o - %s | FileCheck %s --check-prefix=RIGHT --implicit-check-not='@__flexfat_report_oob(' %}
// RUN: %if aarch64-registered-target %{ %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -fsanitize-flexfat-tbi=last-byte -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=RIGHT,LAST --implicit-check-not='@__flexfat_report_oob(' %}
// RUN: %if aarch64-registered-target %{ %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -fsanitize-flexfat-tbi=prior-byte -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=RIGHT,PRIOR --implicit-check-not='@__flexfat_report_oob(' %}
// RUN: %if aarch64-registered-target && !flexfat-custom-config %{ %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -fsanitize-flexfat-tbi=shadow -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=RIGHT,SHADOW --implicit-check-not='@__flexfat_report_oob(' %}
// RUN: %if aarch64-registered-target && !flexfat-custom-config %{ %clang_cc1 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -fsanitize-flexfat-tbi=packed-shadow -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=RIGHT,PACKED --implicit-check-not='@__flexfat_report_oob(' %}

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

// LAST: call void @__flexfat_tbi_abi_last_byte_{{pow2|custom}}_v2()
// PRIOR: call void @__flexfat_tbi_abi_prior_byte_{{pow2|custom}}_v3()
// SHADOW: call void @__flexfat_tbi_abi_v7()
// PACKED: call void @__flexfat_tbi_abi_packed_shadow_pow2_v1()
