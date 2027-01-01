; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s --check-prefixes=CHECK --implicit-check-not='call void @__flexfat_report_'
; RUN: opt -passes='flexfat<whole-access>,verify' -S %s | FileCheck %s --check-prefixes=CHECK --implicit-check-not='call void @__flexfat_report_'
; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %s | FileCheck %s --check-prefixes=CHECK,TAG --implicit-check-not='call void @__flexfat_report_'

; A check for several accesses blames one of the two ends of its range. The
; report must have the operation and the location of that access, with the calls
; it was inlined through. Merged calls would lose it. A tag check has the
; operation, the width and the location of the first access instead.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

; The accesses are inlined from two functions. The last one comes first.
define i8 @inlined(ptr %p, i64 %i) !dbg !4 {
; CHECK-LABEL: define i8 @inlined(
; CHECK-DAG: call void @__flexfat_report_oob({{.*}}, i32 0) [[NOMERGE:#[0-9]+]], !dbg [[LOAD:![0-9]+]]
; CHECK-DAG: call void @__flexfat_report_oob({{.*}}, i32 1) [[NOMERGE]], !dbg [[STORE:![0-9]+]]
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 1, i32 {{.*}}) [[NOMERGE]], !dbg [[STORE]]
; CHECK: store i8 0, ptr %q8
; CHECK: load i8, ptr %q
; CHECK: ret i8
  %q = getelementptr i8, ptr %p, i64 %i, !dbg !10
  %q8 = getelementptr i8, ptr %q, i64 8, !dbg !11
  store i8 0, ptr %q8, !dbg !11
  %a = load i8, ptr %q, !dbg !10
  ret i8 %a, !dbg !12
}

; Neither end of the range is the first access.
define i8 @three(ptr %p, i64 %i) !dbg !20 {
; CHECK-LABEL: define i8 @three(
; CHECK-DAG: call void @__flexfat_report_oob({{.*}}, i32 0) [[NOMERGE]], !dbg [[LOW:![0-9]+]]
; CHECK-DAG: call void @__flexfat_report_oob({{.*}}, i32 0) [[NOMERGE]], !dbg [[LAST:![0-9]+]]
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}}) [[NOMERGE]], !dbg [[FIRST:![0-9]+]]
; CHECK: load i8, ptr %q
; CHECK: ret i8
  %q = getelementptr i8, ptr %p, i64 %i, !dbg !21
  %a = load i8, ptr %q, !dbg !21
  %q1 = getelementptr i8, ptr %q, i64 -1, !dbg !22
  %b = load i8, ptr %q1, !dbg !22
  %q2 = getelementptr i8, ptr %q, i64 1, !dbg !23
  %c = load i8, ptr %q2, !dbg !23
  %ab = add i8 %a, %b, !dbg !21
  %abc = add i8 %ab, %c, !dbg !21
  ret i8 %abc, !dbg !21
}

; Both ends of a range can have the same location.
define void @one_line(ptr %p) !dbg !30 {
; CHECK-LABEL: define void @one_line(
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 0) [[NOMERGE]], !dbg [[LINE:![0-9]+]]
; CHECK: call void @__flexfat_report_oob({{.*}}, i32 1) [[NOMERGE]], !dbg [[LINE]]
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}}) [[NOMERGE]], !dbg [[LINE]]
; CHECK: load i8, ptr %p
; CHECK: ret void
  %a = load i8, ptr %p, !dbg !31
  %q = getelementptr i8, ptr %p, i64 1, !dbg !31
  store i8 %a, ptr %q, !dbg !31
  ret void, !dbg !31
}

; An access without a location does not get that of another access.
define i8 @no_location(ptr %p) !dbg !40 {
; CHECK-LABEL: define i8 @no_location(
; CHECK-DAG: call void @__flexfat_report_oob({{.*}}, i32 0) [[NOMERGE]], !dbg [[KNOWN:![0-9]+]]
; CHECK-DAG: call void @__flexfat_report_oob({{.*}}, i32 0) [[NOMERGE]], !nosanitize
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}}) [[NOMERGE]], !nosanitize
; CHECK: load i8, ptr %p
; CHECK: ret i8
  %a = load i8, ptr %p
  %q = getelementptr i8, ptr %p, i64 1, !dbg !41
  %b = load i8, ptr %q, !dbg !41
  %s = add i8 %a, %b, !dbg !41
  ret i8 %s, !dbg !41
}

; The same holds for a check before a loop.
define void @loop(ptr %p, i64 %n) !dbg !50 {
; CHECK-LABEL: define void @loop(
; CHECK-DAG: call void @__flexfat_report_oob({{.*}}, i32 0) [[NOMERGE]], !dbg [[LOOP_LOAD:![0-9]+]]
; CHECK-DAG: call void @__flexfat_report_oob({{.*}}, i32 1) [[NOMERGE]], !dbg [[LOOP_STORE:![0-9]+]]
; TAG: call void @__flexfat_report_temporal_v3({{.*}}, i64 1, i32 0, i32 {{.*}}) [[NOMERGE]], !dbg [[LOOP_LOAD]]
; CHECK: loop:
; CHECK: ret void
entry:
  br label %loop, !dbg !51
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ], !dbg !51
  %q = getelementptr i8, ptr %p, i64 %i, !dbg !52
  %a = load i8, ptr %q, !dbg !52
  %q8 = getelementptr i8, ptr %q, i64 8, !dbg !53
  store i8 %a, ptr %q8, !dbg !53
  %next = add i64 %i, 1, !dbg !51
  %more = icmp ult i64 %next, %n, !dbg !51
  br i1 %more, label %loop, label %exit, !dbg !51
exit:
  ret void, !dbg !51
}

; The reports of single accesses may be merged.
define void @single(ptr %p) {
; CHECK-LABEL: define void @single(
; CHECK: call void @__flexfat_report_oob({{[^#]*$}}
; TAG: call void @__flexfat_report_temporal_v3({{[^#]*$}}
; CHECK: ret void
  store i8 1, ptr %p
  ret void
}

; CHECK: attributes [[NOMERGE]] = { nomerge }
; CHECK-DAG: [[LOAD]] = !DILocation(line: 2, {{.*}}inlinedAt: [[LOAD_CALL:![0-9]+]])
; CHECK-DAG: [[LOAD_CALL]] = distinct !DILocation(line: 11,
; CHECK-DAG: [[STORE]] = !DILocation(line: 5, {{.*}}inlinedAt: [[STORE_CALL:![0-9]+]])
; CHECK-DAG: [[STORE_CALL]] = distinct !DILocation(line: 10,
; TAG-DAG: [[FIRST]] = !DILocation(line: 21,
; CHECK-DAG: [[LOW]] = !DILocation(line: 22,
; CHECK-DAG: [[LAST]] = !DILocation(line: 23,
; CHECK-DAG: [[LINE]] = !DILocation(line: 31,
; CHECK-DAG: [[KNOWN]] = !DILocation(line: 41,
; CHECK-DAG: [[LOOP_LOAD]] = !DILocation(line: 52,
; CHECK-DAG: [[LOOP_STORE]] = !DILocation(line: 53,

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!2}

!0 = distinct !DICompileUnit(language: DW_LANG_C, file: !1, emissionKind: FullDebug)
!1 = !DIFile(filename: "group.c", directory: "/")
!2 = !{i32 2, !"Debug Info Version", i32 3}
!3 = !DISubroutineType(types: !{})
!4 = distinct !DISubprogram(name: "inlined", scope: !1, file: !1, line: 9, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!5 = distinct !DISubprogram(name: "get", scope: !1, file: !1, line: 1, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!6 = distinct !DISubprogram(name: "set", scope: !1, file: !1, line: 4, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!7 = distinct !DILocation(line: 11, column: 3, scope: !4)
!8 = distinct !DILocation(line: 10, column: 3, scope: !4)
!10 = !DILocation(line: 2, column: 3, scope: !5, inlinedAt: !7)
!11 = !DILocation(line: 5, column: 3, scope: !6, inlinedAt: !8)
!12 = !DILocation(line: 12, column: 3, scope: !4)
!20 = distinct !DISubprogram(name: "three", scope: !1, file: !1, line: 20, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!21 = !DILocation(line: 21, column: 3, scope: !20)
!22 = !DILocation(line: 22, column: 3, scope: !20)
!23 = !DILocation(line: 23, column: 3, scope: !20)
!30 = distinct !DISubprogram(name: "one_line", scope: !1, file: !1, line: 30, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!31 = !DILocation(line: 31, column: 3, scope: !30)
!40 = distinct !DISubprogram(name: "no_location", scope: !1, file: !1, line: 40, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!41 = !DILocation(line: 41, column: 3, scope: !40)
!50 = distinct !DISubprogram(name: "loop", scope: !1, file: !1, line: 50, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!51 = !DILocation(line: 51, column: 3, scope: !50)
!52 = !DILocation(line: 52, column: 3, scope: !50)
!53 = !DILocation(line: 53, column: 3, scope: !50)
