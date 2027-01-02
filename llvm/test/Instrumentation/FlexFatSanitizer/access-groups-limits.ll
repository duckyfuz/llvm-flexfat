; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s --implicit-check-not='call void @__flexfat_report_oob'

; Limits of access groups, which access-groups.ll covers in general.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

; The largest distance from the first access is 2^20, in both directions.
define void @distance(ptr %p) {
; CHECK-LABEL: define void @distance(
; CHECK: icmp ugt i64 2097153,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %p
; CHECK: store i8 0, ptr %above
; CHECK: store i8 0, ptr %below
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %far
; CHECK: ret void
  store i8 0, ptr %p
  %above = getelementptr i8, ptr %p, i64 1048576
  store i8 0, ptr %above
  %below = getelementptr i8, ptr %p, i64 -1048576
  store i8 0, ptr %below
  %far = getelementptr i8, ptr %p, i64 1048577
  store i8 0, ptr %far
  ret void
}

; An access outside every earlier range starts a group that can grow.
define void @two_ranges(ptr %p) {
; CHECK-LABEL: define void @two_ranges(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %p
; CHECK: icmp ugt i64 2,
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %far
; CHECK: store i8 1, ptr %far1
; CHECK: ret void
  store i8 0, ptr %p
  %far = getelementptr i8, ptr %p, i64 4194304
  store i8 0, ptr %far
  %far1 = getelementptr i8, ptr %far, i64 1
  store i8 1, ptr %far1
  ret void
}

; Only the last 16 groups are searched. %c15 pushes out %a, but not %b.
define void @open_groups(ptr %a, ptr %b, ptr %c) {
; CHECK-LABEL: define void @open_groups(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %a
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 0, ptr %b
; CHECK-COUNT-14: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 1, ptr %b
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 2, ptr %b
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1)
; CHECK: store i8 1, ptr %a
; CHECK: ret void
  store i8 0, ptr %a
  store i8 0, ptr %b
  %c1 = getelementptr i8, ptr %c, i64 2097152
  store i8 0, ptr %c1
  %c2 = getelementptr i8, ptr %c, i64 4194304
  store i8 0, ptr %c2
  %c3 = getelementptr i8, ptr %c, i64 6291456
  store i8 0, ptr %c3
  %c4 = getelementptr i8, ptr %c, i64 8388608
  store i8 0, ptr %c4
  %c5 = getelementptr i8, ptr %c, i64 10485760
  store i8 0, ptr %c5
  %c6 = getelementptr i8, ptr %c, i64 12582912
  store i8 0, ptr %c6
  %c7 = getelementptr i8, ptr %c, i64 14680064
  store i8 0, ptr %c7
  %c8 = getelementptr i8, ptr %c, i64 16777216
  store i8 0, ptr %c8
  %c9 = getelementptr i8, ptr %c, i64 18874368
  store i8 0, ptr %c9
  %c10 = getelementptr i8, ptr %c, i64 20971520
  store i8 0, ptr %c10
  %c11 = getelementptr i8, ptr %c, i64 23068672
  store i8 0, ptr %c11
  %c12 = getelementptr i8, ptr %c, i64 25165824
  store i8 0, ptr %c12
  %c13 = getelementptr i8, ptr %c, i64 27262976
  store i8 0, ptr %c13
  %c14 = getelementptr i8, ptr %c, i64 29360128
  store i8 0, ptr %c14
  store i8 1, ptr %b
  %c15 = getelementptr i8, ptr %c, i64 31457280
  store i8 0, ptr %c15
  store i8 2, ptr %b
  store i8 1, ptr %a
  ret void
}
