// RUN: not %clang -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-recover=flexfat -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=UNRECOVERABLE
// RUN: %clang -target aarch64-linux-gnu -fsanitize=flexfat -fsanitize-recover=all -### -c %s 2>&1 | FileCheck %s --check-prefix=FATAL
// RUN: not %clang -target arm64-apple-darwin -fsanitize=flexfat -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=DARWIN
// RUN: not %clang -target x86_64-apple-darwin -fsanitize=flexfat -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=DARWIN
// DARWIN: unsupported option '-fsanitize=flexfat' for target
// UNRECOVERABLE: unsupported argument 'flexfat' to option '-fsanitize-recover='
// FATAL-NOT: "-fsanitize-recover=
// FATAL: "-fsanitize=flexfat"
// FATAL-NOT: "-fsanitize-recover=

int value;
