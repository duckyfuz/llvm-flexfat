; RUN: opt -passes='flexfat,verify' -S %s | FileCheck %s
; RUN: opt -passes='flexfat<no-loop-range-checks>,verify' -S %s | FileCheck %s

; A report from before the loop has the location of an access in the loop, with
; the calls it was inlined through, and not that of the loop itself.

target triple = "aarch64-unknown-linux-gnu"
target datalayout = "e-p:64:64-i64:64-i128:128-n32:64-S128"

define void @fill(ptr %p, i64 %n) !dbg !4 {
; CHECK-LABEL: define void @fill(
; CHECK: call void @__flexfat_report_oob({{.*}}){{( #[0-9]+)?}}, !dbg [[FILL:![0-9]+]]
; CHECK: ret void
entry:
  br label %loop, !dbg !5
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ], !dbg !5
  %q = getelementptr i8, ptr %p, i64 %i, !dbg !5
  store i8 0, ptr %q, !dbg !6
  %next = add i64 %i, 1, !dbg !5
  %more = icmp ult i64 %next, %n, !dbg !5
  br i1 %more, label %loop, label %exit, !dbg !5
exit:
  ret void, !dbg !7
}

define void @inlined(ptr %p, i64 %n) !dbg !8 {
; CHECK-LABEL: define void @inlined(
; CHECK: call void @__flexfat_report_oob({{.*}}){{( #[0-9]+)?}}, !dbg [[INLINED:![0-9]+]]
; CHECK: ret void
entry:
  store i32 0, ptr %p, !dbg !9, !nosanitize !13
  br label %loop, !dbg !11
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %loop ], !dbg !11
  %q = getelementptr i8, ptr %p, i64 %i, !dbg !11
  store i8 0, ptr %q, !dbg !12
  %next = add i64 %i, 1, !dbg !11
  %more = icmp ult i64 %next, %n, !dbg !11
  br i1 %more, label %loop, label %exit, !dbg !11
exit:
  ret void, !dbg !9
}

; CHECK-DAG: [[FILL_SCOPE:![0-9]+]] = distinct !DISubprogram(name: "fill"
; CHECK-DAG: [[INLINED_SCOPE:![0-9]+]] = distinct !DISubprogram(name: "inlined"
; CHECK-DAG: [[FILL]] = !DILocation(line: 3, {{.*}}scope: [[FILL_SCOPE]])
; CHECK-DAG: [[INLINED]] = !DILocation(line: 3, {{.*}}scope: [[FILL_SCOPE]], inlinedAt: [[CALL:![0-9]+]])
; CHECK-DAG: [[CALL]] = distinct !DILocation(line: 8, {{.*}}scope: [[INLINED_SCOPE]])

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!2}

!0 = distinct !DICompileUnit(language: DW_LANG_C, file: !1, emissionKind: FullDebug)
!1 = !DIFile(filename: "loop.c", directory: "/")
!2 = !{i32 2, !"Debug Info Version", i32 3}
!3 = !DISubroutineType(types: !13)
!4 = distinct !DISubprogram(name: "fill", scope: !1, file: !1, line: 1, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!5 = !DILocation(line: 2, column: 3, scope: !4)
!6 = !DILocation(line: 3, column: 5, scope: !4)
!7 = !DILocation(line: 4, column: 1, scope: !4)
!8 = distinct !DISubprogram(name: "inlined", scope: !1, file: !1, line: 6, type: !3, unit: !0, spFlags: DISPFlagDefinition)
!9 = !DILocation(line: 7, column: 3, scope: !8)
!10 = distinct !DILocation(line: 8, column: 3, scope: !8)
!11 = !DILocation(line: 2, column: 3, scope: !4, inlinedAt: !10)
!12 = !DILocation(line: 3, column: 5, scope: !4, inlinedAt: !10)
!13 = !{}
