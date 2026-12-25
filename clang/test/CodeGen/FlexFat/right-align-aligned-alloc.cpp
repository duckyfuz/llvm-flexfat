// RUN: %if x86-registered-target %{ %clang_cc1 -std=c++17 -triple x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -O0 -emit-llvm -o - %s | FileCheck %s --implicit-check-not='align 64' --implicit-check-not='"align"(' --implicit-check-not=allocalign %}
// RUN: %if x86-registered-target %{ %clang_cc1 -std=c++17 -triple x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -O2 -emit-llvm -o - %s | FileCheck %s --implicit-check-not='align 64' --implicit-check-not='"align"(' --implicit-check-not=allocalign %}
// RUN: %if x86-registered-target %{ %clang_cc1 -std=c++17 -triple x86_64-linux-gnu -fsanitize=flexfat -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,DEFAULT %}
// RUN: %if x86-registered-target %{ %clang_cc1 -std=c++17 -triple x86_64-linux-gnu -fsanitize=flexfat -O2 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,DEFAULT,DEFAULT-O2 %}
// RUN: %if aarch64-registered-target %{ %clang_cc1 -std=c++17 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -O2 -emit-llvm -o - %s | FileCheck %s --implicit-check-not='align 64' --implicit-check-not='"align"(' --implicit-check-not=allocalign %}

// In right-align mode the compiler must not assume that an allocation has the
// requested alignment. Clang assumes it for alloc_align functions and aligned
// operator new. LLVM assumes it for the library functions, even when they are
// declared without the attribute, like memalign here, and for new expressions.

typedef __SIZE_TYPE__ size_t;
namespace std {
enum class align_val_t : size_t {};
struct nothrow_t {};
extern const nothrow_t nothrow;
} // namespace std
void *operator new(size_t, std::align_val_t, const std::nothrow_t &) noexcept;
void *operator new[](size_t, std::align_val_t, const std::nothrow_t &) noexcept;

extern "C" {
void *aligned_alloc(size_t alignment, size_t size);
void *memalign(size_t alignment, size_t size);
__attribute__((alloc_align(1))) void *custom_alloc(size_t alignment,
                                                   size_t size);

// CHECK-LABEL: define {{.*}}ptr @constant_aligned_alloc(
// DEFAULT: call {{.*}}align 64 {{.*}}ptr @aligned_alloc(
// CHECK: call void @llvm.memset.p0.i64(ptr {{.*}}, i8 0, i64 64,
void *constant_aligned_alloc() {
  return __builtin_memset(aligned_alloc(64, 128), 0, 64);
}

// CHECK-LABEL: define {{.*}}ptr @constant_memalign(
// CHECK: call {{.*}}ptr @memalign(
// CHECK: call void @llvm.memset.p0.i64(
// DEFAULT-O2-SAME: align 64
// CHECK-SAME: i8 0, i64 64,
void *constant_memalign() {
  return __builtin_memset(memalign(64, 128), 0, 64);
}

// CHECK-LABEL: define {{.*}}ptr @constant_attribute(
// DEFAULT: call {{.*}}align 64 {{.*}}ptr @custom_alloc(
// CHECK: call void @llvm.memset.p0.i64(ptr {{.*}}, i8 0, i64 64,
void *constant_attribute() {
  return __builtin_memset(custom_alloc(64, 128), 0, 64);
}

// CHECK-LABEL: define {{.*}}ptr @constant_new(
// DEFAULT: call {{.*}}align 64 {{.*}}ptr @_ZnwmSt11align_val_t(
// CHECK: call void @llvm.memset.p0.i64(ptr {{.*}}, i8 0, i64 64,
void *constant_new() {
  return __builtin_memset(operator new(128, std::align_val_t(64)), 0, 64);
}

// CHECK-LABEL: define {{.*}}ptr @constant_new_nothrow(
// DEFAULT: call {{.*}}align 64 {{.*}}ptr @_ZnwmSt11align_val_tRKSt9nothrow_t(
// CHECK: call void @llvm.memset.p0.i64(ptr {{.*}}, i8 0, i64 64,
void *constant_new_nothrow() {
  return __builtin_memset(operator new(128, std::align_val_t(64), std::nothrow), 0, 64);
}

// CHECK-LABEL: define {{.*}}ptr @constant_new_expression(
// DEFAULT: call {{.*}}align 64 {{.*}}ptr @_ZnamSt11align_val_t(
// CHECK: call void @llvm.memset.p0.i64(ptr {{.*}}, i8 0, i64 64,
void *constant_new_expression() {
  return __builtin_memset(new (std::align_val_t(64)) char[128], 0, 64);
}

// CHECK-LABEL: define {{.*}}ptr @constant_new_expression_nothrow(
// DEFAULT: call {{.*}}align 64 {{.*}}ptr @_ZnamSt11align_val_tRKSt9nothrow_t(
// CHECK: call void @llvm.memset.p0.i64(ptr {{.*}}, i8 0, i64 64,
void *constant_new_expression_nothrow() {
  return __builtin_memset(new (std::align_val_t(64), std::nothrow) char[128], 0, 64);
}

// CHECK-LABEL: define {{.*}}ptr @variable_aligned_alloc(
// CHECK: [[P:%.*]] = {{.*}}call {{.*}}ptr @aligned_alloc(
// DEFAULT: call void @llvm.assume(i1 true) [ "align"(ptr [[P]], i64 {{.*}}) ]
// CHECK: call void @llvm.memset.p0.i64(ptr {{.*}}, i8 0, i64 64,
void *variable_aligned_alloc(size_t alignment) {
  return __builtin_memset(aligned_alloc(alignment, 128), 0, 64);
}

// CHECK-LABEL: define {{.*}}ptr @variable_attribute(
// CHECK: [[P:%.*]] = {{.*}}call {{.*}}ptr @custom_alloc(
// DEFAULT: call void @llvm.assume(i1 true) [ "align"(ptr [[P]], i64 {{.*}}) ]
// CHECK: call void @llvm.memset.p0.i64(ptr {{.*}}, i8 0, i64 64,
void *variable_attribute(size_t alignment) {
  return __builtin_memset(custom_alloc(alignment, 128), 0, 64);
}

// CHECK-LABEL: define {{.*}}ptr @variable_new(
// CHECK: [[P:%.*]] = {{.*}}call {{.*}}ptr @_ZnwmSt11align_val_t(
// DEFAULT: call void @llvm.assume(i1 true) [ "align"(ptr [[P]], i64 {{.*}}) ]
// CHECK: call void @llvm.memset.p0.i64(ptr {{.*}}, i8 0, i64 64,
void *variable_new(size_t alignment) {
  return __builtin_memset(operator new(128, std::align_val_t(alignment)), 0, 64);
}

// CHECK-LABEL: define {{.*}}ptr @variable_new_nothrow(
// CHECK: [[P:%.*]] = {{.*}}call {{.*}}ptr @_ZnwmSt11align_val_tRKSt9nothrow_t(
// DEFAULT: call void @llvm.assume(i1 true) [ "align"(ptr [[P]], i64 {{.*}}) ]
// CHECK: call void @llvm.memset.p0.i64(ptr {{.*}}, i8 0, i64 64,
void *variable_new_nothrow(size_t alignment) {
  return __builtin_memset(operator new(128, std::align_val_t(alignment), std::nothrow), 0, 64);
}
}
