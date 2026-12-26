; RUN: opt -passes='flexfat,verify' -S %S/accesses.ll -o %t.accesses.once
; RUN: opt -passes='flexfat,flexfat,verify' -S %S/accesses.ll -o %t.accesses.twice
; RUN: diff %t.accesses.once %t.accesses.twice
; RUN: opt -passes='flexfat,default<O2>,flexfat,verify' -disable-output %S/accesses.ll
; RUN: opt -passes='default<O3>,flexfat,function(early-cse<memssa>,instcombine<no-verify-fixpoint>,simplifycfg),verify' -disable-output %S/accesses.ll

; RUN: opt -passes='flexfat,verify' -S %S/escapes.ll -o %t.escapes.once
; RUN: opt -passes='flexfat,flexfat,verify' -S %S/escapes.ll -o %t.escapes.twice
; RUN: diff %t.escapes.once %t.escapes.twice
; RUN: opt -passes='flexfat,default<O2>,flexfat,verify' -disable-output %S/escapes.ll
; RUN: opt -passes='default<O3>,flexfat,function(early-cse<memssa>,instcombine<no-verify-fixpoint>,simplifycfg),verify' -disable-output %S/escapes.ll

; RUN: opt -passes='flexfat,verify' -S %S/base-recovery.ll -o %t.base-recovery.once
; RUN: opt -passes='flexfat,flexfat,verify' -S %S/base-recovery.ll -o %t.base-recovery.twice
; RUN: diff %t.base-recovery.once %t.base-recovery.twice
; RUN: opt -passes='flexfat,default<O2>,flexfat,verify' -disable-output %S/base-recovery.ll
; RUN: opt -passes='default<O3>,flexfat,function(early-cse<memssa>,instcombine<no-verify-fixpoint>,simplifycfg),verify' -disable-output %S/base-recovery.ll

; RUN: opt -passes='flexfat,verify' -S %S/undefined-pointers.ll -o %t.undefined-pointers.once
; RUN: opt -passes='flexfat,flexfat,verify' -S %S/undefined-pointers.ll -o %t.undefined-pointers.twice
; RUN: diff %t.undefined-pointers.once %t.undefined-pointers.twice
; RUN: opt -passes='flexfat,default<O2>,flexfat,verify' -disable-output %S/undefined-pointers.ll
; RUN: opt -passes='default<O3>,flexfat,function(early-cse<memssa>,instcombine<no-verify-fixpoint>,simplifycfg),verify' -disable-output %S/undefined-pointers.ll

; RUN: opt -passes='flexfat<tbi=last-byte>,verify' -S %S/temporal-accesses.ll -o %t.temporal-accesses.once
; RUN: opt -passes='flexfat<tbi=last-byte>,flexfat<tbi=last-byte>,verify' -S %S/temporal-accesses.ll -o %t.temporal-accesses.twice
; RUN: diff %t.temporal-accesses.once %t.temporal-accesses.twice

; RUN: opt -passes='flexfat<right-align>,verify' -S %S/right-align.ll -o %t.right-align.once
; RUN: opt -passes='flexfat<right-align>,flexfat<right-align>,verify' -S %S/right-align.ll -o %t.right-align.twice
; RUN: diff %t.right-align.once %t.right-align.twice
; RUN: opt -passes='flexfat<right-align>,default<O2>,flexfat<right-align>,verify' -disable-output %S/right-align.ll

; RUN: opt -passes='function(require<domtree>),flexfat,function(verify<domtree>)' -disable-output %S/accesses.ll
