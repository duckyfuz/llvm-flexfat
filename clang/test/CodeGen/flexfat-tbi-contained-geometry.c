// RUN: %clang -target aarch64-linux-gnu -O2 -S -emit-llvm -fsanitize=flexfat -fsanitize-flexfat-tbi=last-byte %s -o - | FileCheck %s

// Accesses proven to share an allocation share its metadata geometry.
extern void *malloc(unsigned long);

int contained(void) {
  volatile int *p = (volatile int *)malloc(64);
  return p[1] + p[2];
}

// CHECK-LABEL: define {{.*}} @contained(
// CHECK: %[[META:flexfat.metadata.*]] = {{inttoptr|select}}
// CHECK: load i8, ptr %[[META]]
// CHECK: load volatile i32
// CHECK-NOT: load i8
// CHECK: load volatile i32
// CHECK-NOT: load i8
// CHECK: ret i32
