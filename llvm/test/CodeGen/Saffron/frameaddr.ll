; RUN: llc -mtriple=saffron-unknown-elf -O2 < %s | FileCheck %s
; __builtin_frame_address / __builtin_return_address. Frame records: fp (r18)
; is sp at entry, the return address is at fp - 8, the caller's fp at fp - 16.

declare ptr @llvm.frameaddress.p0(i32)
declare ptr @llvm.returnaddress(i32)

; CHECK-LABEL: ra0:
; CHECK: mov r3, r1
; CHECK-NEXT: ret
define ptr @ra0() {
  %r = call ptr @llvm.returnaddress(i32 0)
  ret ptr %r
}

; CHECK-LABEL: fa0:
; CHECK: add r18, r2, #16
; CHECK: mov r3, r18
define ptr @fa0() {
  %r = call ptr @llvm.frameaddress.p0(i32 0)
  ret ptr %r
}

; CHECK-LABEL: ra1:
; CHECK: add r18, r2, #16
; CHECK: ld r3, [r18 + -16]
; CHECK: ld r3, [r3 + -8]
define ptr @ra1() {
  %r = call ptr @llvm.returnaddress(i32 1)
  ret ptr %r
}
