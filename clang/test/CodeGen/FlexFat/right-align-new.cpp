// RUN: %if x86-registered-target %{ %clang_cc1 -std=c++17 -triple x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,RIGHT %}
// RUN: %if x86-registered-target %{ %clang_cc1 -std=c++17 -triple x86_64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -O2 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,RIGHT %}
// RUN: %if x86-registered-target %{ %clang_cc1 -std=c++17 -triple x86_64-linux-gnu -fsanitize=flexfat -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,DEFAULT %}
// RUN: %if x86-registered-target %{ %clang_cc1 -std=c++17 -triple x86_64-linux-gnu -fsanitize=flexfat -O2 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,DEFAULT %}
// RUN: %if aarch64-registered-target %{ %clang_cc1 -std=c++17 -triple aarch64-linux-gnu -fsanitize=flexfat -fsanitize-flexfat-right-align -O0 -emit-llvm -o - %s | FileCheck %s --check-prefixes=CHECK,RIGHT %}

// In right-align mode the result of operator new has only the alignment of its
// type. The macro and the selected operator are the same in both modes.

static_assert(__STDCPP_DEFAULT_NEW_ALIGNMENT__ == 16);

struct Words {
  long a, b;
};
struct Bytes {
  char bytes[16];
};
struct alignas(16) Aligned {
  char bytes[16];
};
struct alignas(64) OverAligned {
  char bytes[64];
};

// CHECK-LABEL: define {{.*}}ptr @words(
// CHECK: [[P:%.*]] = {{.*}}call {{.*}}ptr @_Znwm(i64 noundef 16)
// RIGHT: call void @llvm.memset.p0.i64(ptr {{.*}}align 8 {{.*}}[[P]], i8 0, i64 16,
// DEFAULT: call void @llvm.memset.p0.i64(ptr {{.*}}align 16 {{.*}}[[P]], i8 0, i64 16,
extern "C" Words *words() { return new Words(); }

// CHECK-LABEL: define {{.*}}ptr @bytes(
// CHECK: [[P:%.*]] = {{.*}}call {{.*}}ptr @_Znwm(i64 noundef 16)
// RIGHT: call void @llvm.memset.p0.i64(ptr {{((noundef|nonnull|align 1|dereferenceable\([0-9]+\)) )*}}[[P]], i8 0, i64 16,
// DEFAULT: call void @llvm.memset.p0.i64(ptr {{.*}}align 16 {{.*}}[[P]], i8 0, i64 16,
extern "C" Bytes *bytes() { return new Bytes(); }

// CHECK-LABEL: define {{.*}}ptr @words_array(
// CHECK: [[P:%.*]] = {{.*}}call {{.*}}ptr @_Znam(i64 noundef 64)
// RIGHT: call void @llvm.memset.p0.i64(ptr {{.*}}align 8 {{.*}}[[P]], i8 0, i64 64,
// DEFAULT: call void @llvm.memset.p0.i64(ptr {{.*}}align 16 {{.*}}[[P]], i8 0, i64 64,
extern "C" Words *words_array() { return new Words[4](); }

// CHECK-LABEL: define {{.*}}ptr @bytes_array(
// CHECK: [[P:%.*]] = {{.*}}call {{.*}}ptr @_Znam(i64 noundef 64)
// RIGHT: call void @llvm.memset.p0.i64(ptr {{((noundef|nonnull|align 1|dereferenceable\([0-9]+\)) )*}}[[P]], i8 0, i64 64,
// DEFAULT: call void @llvm.memset.p0.i64(ptr {{.*}}align 16 {{.*}}[[P]], i8 0, i64 64,
extern "C" Bytes *bytes_array() { return new Bytes[4](); }

// CHECK-LABEL: define {{.*}}ptr @aligned(
// CHECK: [[P:%.*]] = {{.*}}call {{.*}}ptr @_Znwm(i64 noundef 16)
// CHECK: call void @llvm.memset.p0.i64(ptr {{.*}}align 16 {{.*}}[[P]], i8 0, i64 16,
extern "C" Aligned *aligned() { return new Aligned(); }

// CHECK-LABEL: define {{.*}}ptr @over_aligned(
// CHECK: call {{.*}}ptr @_ZnwmSt11align_val_t(i64 noundef 64, i64 noundef 64)
extern "C" OverAligned *over_aligned() { return new OverAligned(); }
