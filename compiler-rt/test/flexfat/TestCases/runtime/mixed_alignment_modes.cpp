// UNSUPPORTED: aarch64-target-arch
// RUN: %clangxx_flexfat -c %s -o %t.o
// RUN: %clangxx_flexfat %t.o -o %t && %run %t
// RUN: %if right-align %{ not %clangxx_flexfat -fno-sanitize-flexfat-right-align %t.o -o %t.default 2>&1 | FileCheck %s --check-prefix=RIGHT-ALIGN %}
// RUN: %if !right-align %{ not %clangxx_flexfat -fsanitize-flexfat-right-align %t.o -o %t.right-align 2>&1 | FileCheck %s --check-prefix=DEFAULT %}

#include "../flexfat_test.h"

int main() {
  volatile char *p = allocate(17);
  p[opaque(16)] = 1;
}
// RIGHT-ALIGN: undefined {{.*}}__flexfat_report_oob_right_align{{[^a-z_]|$}}
// DEFAULT: undefined {{.*}}__flexfat_report_oob{{[^a-z_]|$}}
