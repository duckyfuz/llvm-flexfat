// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=off %s 2>&1 | FileCheck %s --check-prefix=OFF
// OFF: "-fsanitize-flexfat-tbi=off"
// OFF: libclang_rt.flexfat.a

// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte %s 2>&1 | FileCheck %s --check-prefix=LAST-BYTE
// LAST-BYTE: "-fsanitize-flexfat-tbi=last-byte"
// LAST-BYTE: libclang_rt.flexfat_tbi_last_byte.a

// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=prior-byte %s 2>&1 | FileCheck %s --check-prefix=PRIOR-BYTE
// PRIOR-BYTE: "-fsanitize-flexfat-tbi=prior-byte"
// PRIOR-BYTE: libclang_rt.flexfat_tbi_prior_byte.a

// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=shadow %s 2>&1 | FileCheck %s --check-prefix=SHADOW
// SHADOW: "-fsanitize-flexfat-tbi=shadow"
// SHADOW: libclang_rt.flexfat_tbi.a

// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=packed-shadow %s 2>&1 | FileCheck %s --check-prefix=PACKED-SHADOW
// PACKED-SHADOW: "-fsanitize-flexfat-tbi=packed-shadow"
// PACKED-SHADOW: libclang_rt.flexfat_tbi_packed_shadow.a

// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat %s 2>&1 | FileCheck %s --check-prefix=DEFAULT
// DEFAULT-NOT: -fsanitize-flexfat-check-whole-access
// DEFAULT: libclang_rt.flexfat.a

// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-check-whole-access %s 2>&1 | FileCheck %s --check-prefix=WHOLE
// WHOLE: "-fsanitize-flexfat-check-whole-access"

// RUN: %clang -### -target x86_64-linux-gnu -fsanitize=flexfat -fno-sanitize-flexfat-right-align -fsanitize-flexfat-right-align %s 2>&1 | FileCheck %s --check-prefix=RIGHT
// RUN: %clang -### -target x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align %s 2>&1 | FileCheck %s --check-prefix=RIGHT
// RIGHT: "-fsanitize-flexfat-right-align"
// RIGHT-NOT: libclang_rt.flexfat
// RIGHT: libclang_rt.flexfat_right_align{{(-x86_64)?}}.a
// RIGHT-NOT: libclang_rt.flexfat

// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat %s 2>&1 | FileCheck %s --check-prefix=NO-RIGHT
// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -fno-sanitize-flexfat-right-align %s 2>&1 | FileCheck %s --check-prefix=NO-RIGHT
// RUN: %clang -### -target x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -fno-sanitize-flexfat-right-align %s 2>&1 | FileCheck %s --check-prefix=NO-RIGHT
// NO-RIGHT-NOT: "-fsanitize-flexfat-right-align"
// NO-RIGHT-NOT: right_align
// NO-RIGHT: libclang_rt.flexfat{{(-x86_64)?}}.a
// NO-RIGHT-NOT: right_align

// Disabling interior-free checks selects a runtime built without them.
// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=off -fno-sanitize-flexfat-check-interior-free %s 2>&1 | FileCheck %s --check-prefix=NO-INTERIOR -DRT=flexfat
// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte -fno-sanitize-flexfat-check-interior-free %s 2>&1 | FileCheck %s --check-prefix=NO-INTERIOR -DRT=flexfat_tbi_last_byte
// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=prior-byte -fno-sanitize-flexfat-check-interior-free %s 2>&1 | FileCheck %s --check-prefix=NO-INTERIOR -DRT=flexfat_tbi_prior_byte
// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=shadow -fno-sanitize-flexfat-check-interior-free %s 2>&1 | FileCheck %s --check-prefix=NO-INTERIOR -DRT=flexfat_tbi
// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=packed-shadow -fno-sanitize-flexfat-check-interior-free %s 2>&1 | FileCheck %s --check-prefix=NO-INTERIOR -DRT=flexfat_tbi_packed_shadow
// NO-INTERIOR: libclang_rt.[[RT]]_no_interior_free.a
// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fno-sanitize-flexfat-check-interior-free -fsanitize-flexfat-check-interior-free %s 2>&1 | FileCheck %s --check-prefix=DEFAULT

// Right-align mode turns interior-free checks off, and rejects a request for them.
// RUN: %clang -### -target x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -fno-sanitize-flexfat-check-interior-free %s 2>&1 | FileCheck %s --check-prefix=RIGHT
// RUN: %clang -### -target x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -fsanitize-flexfat-check-interior-free -fno-sanitize-flexfat-check-interior-free %s 2>&1 | FileCheck %s --check-prefix=RIGHT
// RUN: %clang -### -target x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -fno-sanitize-flexfat-right-align -fsanitize-flexfat-check-interior-free %s 2>&1 | FileCheck %s --check-prefix=NO-RIGHT
// RUN: not %clang -target x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -fsanitize-flexfat-check-interior-free -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=RIGHT-INTERIOR
// RUN: not %clang -target x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-check-interior-free -fsanitize-flexfat-right-align -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=RIGHT-INTERIOR
// RIGHT-INTERIOR: invalid argument '-fsanitize-flexfat-check-interior-free' not allowed with '-fsanitize-flexfat-right-align'

// RUN: %clang -### -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=off -fsanitize-flexfat-tbi=last-byte %s 2>&1 | FileCheck %s --check-prefix=LAST-BYTE

// RUN: not %clang -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=invalid -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=INVALID
// INVALID: unsupported argument 'invalid' to option '-fsanitize-flexfat-tbi='

// RUN: not %clang -target x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=TARGET
// TARGET: unsupported option '-fsanitize-flexfat-tbi=last-byte' for target

// RUN: not %clang -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=RIGHT-TARGET
// RUN: not %clang -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte -fsanitize-flexfat-right-align -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=RIGHT-TARGET
// RIGHT-TARGET: unsupported option '-fsanitize-flexfat-right-align' for target 'aarch64-unknown-linux-gnu'

// RUN: not %clang -target aarch64-linux-gnu -fsanitize-flexfat-tbi=last-byte -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=DEPENDENCY
// RUN: not %clang -target aarch64-linux-gnu -fsanitize-flexfat-check-whole-access -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=DEPENDENCY
// RUN: not %clang -target x86_64-linux-gnu -fsanitize-flexfat-right-align -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=DEPENDENCY
// RUN: not %clang -target aarch64-linux-gnu -fno-sanitize-flexfat-check-interior-free -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=DEPENDENCY
// DEPENDENCY: only allowed with '-fsanitize=flexfat'

// RUN: not %clang -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-recover=flexfat -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=RECOVER
// RECOVER: unsupported argument 'flexfat' to option '-fsanitize-recover='

// RUN: not %clang -target aarch64-linux-gnu -fsanitize=flexfat,address -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=CONFLICT -DOTHER=address
// RUN: not %clang -target aarch64-linux-gnu -fsanitize=flexfat,hwaddress -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=CONFLICT -DOTHER=hwaddress
// RUN: not %clang -target aarch64-linux-gnu -fsanitize=flexfat,leak -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=CONFLICT -DOTHER=leak
// RUN: not %clang -target aarch64-linux-gnu -fsanitize=flexfat,memory -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=CONFLICT -DOTHER=memory
// RUN: not %clang -target aarch64-linux-gnu -fsanitize=flexfat,scudo -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=CONFLICT -DOTHER=scudo
// RUN: not %clang -target aarch64-linux-gnu -fsanitize=flexfat,thread -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=CONFLICT -DOTHER=thread
// RUN: not %clang -target aarch64-linux-gnu -fsanitize=flexfat,type -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=CONFLICT -DOTHER=type
// CONFLICT: invalid argument '-fsanitize=flexfat' not allowed with '-fsanitize=[[OTHER]]'

int main(void) { return 0; }
