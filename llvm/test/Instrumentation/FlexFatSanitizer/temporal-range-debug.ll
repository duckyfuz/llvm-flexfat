; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_temporal'
; RUN: opt -passes='flexfat<tbi=last-byte;no-loop-range-checks>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,OFF --implicit-check-not='call void @__flexfat_report_temporal'
; RUN: opt -passes='flexfat<tbi=prior-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_temporal'
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=shadow>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_temporal' %}
; RUN: %if !flexfat-custom-config %{ opt -passes='flexfat<tbi=packed-shadow>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,ON --implicit-check-not='call void @__flexfat_report_temporal' %}

; If the tag is wrong, it is so at the first access. A tag check for several
; accesses must have the width, the operation and the location of that access,
; with the calls it was inlined through, wherever the access is in its range.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

; The first access is the highest one.
define i8 @group(ptr %p, i64 %i) !dbg !4 {
; CHECK-LABEL: define i8 @group(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 4, i32 1, i32 {{.*}}){{( #[0-9]+)?}}, !dbg [[STORE:![0-9]+]]
; CHECK: store i32 0, ptr %q8
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}}){{( #[0-9]+)?}}, !dbg [[LOAD:![0-9]+]]
; CHECK: load i8, ptr %q
; CHECK: ret i8
  %q = getelementptr i8, ptr %p, i64 %i, !dbg !10
  %q8 = getelementptr i8, ptr %q, i64 8, !dbg !11
  store i32 0, ptr %q8, !dbg !11
  %a = load i8, ptr %q, !dbg !10
  ret i8 %a, !dbg !12
}

; The first access is in the middle, and the loop walks down.
define void @loop(ptr %p, i64 %n) !dbg !20 {
; CHECK-LABEL: define void @loop(
; ON: call void @__flexfat_report_temporal_v3({{.*}}, i64 2, i32 0, i32 {{.*}}){{( #[0-9]+)?}}, !dbg [[LOOP_LOAD:![0-9]+]]
; CHECK: {{^}}loop:
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 2, i32 0, i32 {{.*}}){{( #[0-9]+)?}}, !dbg [[LOOP_LOAD:![0-9]+]]
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}}){{( #[0-9]+)?}}, !dbg [[LOOP_LOW:![0-9]+]]
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}}){{( #[0-9]+)?}}, !dbg [[LOOP_HIGH:![0-9]+]]
; CHECK: ret void
entry:
  %count = and i64 %n, 4294967295, !dbg !21
  br label %loop, !dbg !21
loop:
  %i = phi i64 [ %count, %entry ], [ %next, %loop ], !dbg !21
  %q = getelementptr i16, ptr %p, i64 %i, !dbg !22
  %a = load i16, ptr %q, !dbg !22
  %low = getelementptr i8, ptr %q, i64 -8, !dbg !23
  store i8 0, ptr %low, !dbg !23
  %high = getelementptr i8, ptr %q, i64 8, !dbg !24
  store i8 0, ptr %high, !dbg !24
  %next = add i64 %i, -1, !dbg !21
  %more = icmp ne i64 %next, 0, !dbg !21
  br i1 %more, label %loop, label %exit, !dbg !21
exit:
  ret void, !dbg !21
}

; An access without a location does not get that of another access.
define i8 @no_location(ptr %p) !dbg !30 {
; CHECK-LABEL: define i8 @no_location(
; CHECK: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}}){{( #[0-9]+)?}}, !nosanitize
; CHECK: load i8, ptr %p
; OFF: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}}){{( #[0-9]+)?}}, !dbg [[KNOWN:![0-9]+]]
; CHECK: ret i8
  %a = load i8, ptr %p
  %q = getelementptr i8, ptr %p, i64 1, !dbg !31
  %b = load i8, ptr %q, !dbg !31
  %s = add i8 %a, %b, !dbg !31
  ret i8 %s, !dbg !31
}

; CHECK-DAG: [[STORE]] = !DILocation(line: 5, {{.*}}inlinedAt: [[STORE_CALL:![0-9]+]])
; CHECK-DAG: [[STORE_CALL]] = distinct !DILocation(line: 10,
; OFF-DAG: [[LOAD]] = !DILocation(line: 2,
; CHECK-DAG: [[LOOP_LOAD]] = !DILocation(line: 22,
; OFF-DAG: [[LOOP_LOW]] = !DILocation(line: 23,
; OFF-DAG: [[LOOP_HIGH]] = !DILocation(line: 24,
; OFF-DAG: [[KNOWN]] = !DILocation(line: 31,

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!2}

!0 = distinct !DICompileUnit(language: DW_LANG_C, file: !1, emissionKind: FullDebug)
!1 = !DIFile(filename: "range.c", directory: "/")
!2 = !{i32 2, !"Debug Info Version", i32 3}
!3 = !DISubroutineType(types: !{})
!4 = distinct !DISubprogram(name: "group", scope: !1, file: !1, line: 9, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!5 = distinct !DISubprogram(name: "get", scope: !1, file: !1, line: 1, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!6 = distinct !DISubprogram(name: "set", scope: !1, file: !1, line: 4, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!7 = distinct !DILocation(line: 11, column: 3, scope: !4)
!8 = distinct !DILocation(line: 10, column: 3, scope: !4)
!10 = !DILocation(line: 2, column: 3, scope: !5, inlinedAt: !7)
!11 = !DILocation(line: 5, column: 3, scope: !6, inlinedAt: !8)
!12 = !DILocation(line: 12, column: 3, scope: !4)
!20 = distinct !DISubprogram(name: "loop", scope: !1, file: !1, line: 20, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!21 = !DILocation(line: 21, column: 3, scope: !20)
!22 = !DILocation(line: 22, column: 3, scope: !20)
!23 = !DILocation(line: 23, column: 3, scope: !20)
!24 = !DILocation(line: 24, column: 3, scope: !20)
!30 = distinct !DISubprogram(name: "no_location", scope: !1, file: !1, line: 30, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!31 = !DILocation(line: 31, column: 3, scope: !30)
