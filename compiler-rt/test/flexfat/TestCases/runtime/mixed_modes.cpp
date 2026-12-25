// RUN: %clangxx_flexfat -O2 -ffunction-sections -fdata-sections -c %s -o %t.o
// RUN: %clangxx_flexfat %t.o -Wl,--gc-sections -o %t && %run %t
// RUN: %if tbi %{ not %clangxx %t.o -Wl,--gc-sections -o %t.none 2>&1 | FileCheck %s %}
// RUN: %if tbi %{ not %clangxx -fsanitize=flexfat %t.o -Wl,--gc-sections -o %t.off 2>&1 | FileCheck %s %}
// RUN: %if tbi && !tbi-last-byte %{ not %clangxx -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte %t.o -Wl,--gc-sections -o %t.last-byte 2>&1 | FileCheck %s %}
// RUN: %if tbi && !tbi-prior-byte %{ not %clangxx -fsanitize=flexfat -fsanitize-flexfat-tbi=prior-byte %t.o -Wl,--gc-sections -o %t.prior-byte 2>&1 | FileCheck %s %}
// RUN: %if tbi && !custom-sizes && !tbi-shadow %{ not %clangxx -fsanitize=flexfat -fsanitize-flexfat-tbi=shadow %t.o -Wl,--gc-sections -o %t.shadow 2>&1 | FileCheck %s %}
// RUN: %if tbi && !custom-sizes && !tbi-packed-shadow %{ not %clangxx -fsanitize=flexfat -fsanitize-flexfat-tbi=packed-shadow %t.o -Wl,--gc-sections -o %t.packed-shadow 2>&1 | FileCheck %s %}

int main() {}
// CHECK: undefined {{.*}}__flexfat_tbi_abi
