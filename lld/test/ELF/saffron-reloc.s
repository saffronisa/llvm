# REQUIRES: saffron
# RUN: llvm-mc -filetype=obj -triple=saffron %s -o %t.o
# RUN: ld.lld %t.o --Ttext=0x10000 --Tdata=0x20000 --defsym=small=-5 \
# RUN:   --defsym=big=0x123456789abc --defsym=far=0x10020 -o %t
# RUN: llvm-objdump -d -s --no-show-raw-insn %t | FileCheck %s

## The Saffron relocations of docs/abi.md, applied by lld. Each instruction
## is a 32-byte bundle; ALU fields are patched in slot 1, control targets in
## slot 0.

  .text
  .globl _start
_start:
  ldiu   r3, #%lo24(big)          ; R_SAFFRON_ABS_LO24
  ldiuh  r3, #%hi24(big)          ; R_SAFFRON_ABS_HI24
  ldi    r4, #small               ; R_SAFFRON_IMM24
  add    r5, r5, #small+4         ; R_SAFFRON_IMM24, addend 4
  ld     r6, [r7 + small]         ; R_SAFFRON_IMM24 in a memory offset
  call   far                      ; R_SAFFRON_PCREL32, backward
  jmp    _start                   ; R_SAFFRON_PCREL32 to the section start

# CHECK:      Contents of section .data:
# CHECK-NEXT: 20000 bc9a7856 34120000 fbffffff b09a7656
# CHECK-NEXT: 20010 34120000 ecfffeff
# CHECK:      <_start>:
# CHECK-NEXT: 10000: ldiu r3, #0x789abc
# CHECK-NEXT: 10020: ldiuh r3, #0x123456
# CHECK-NEXT: 10040: ldi r4, #-0x5
# CHECK-NEXT: 10060: add r5, r5, #-0x1
# CHECK-NEXT: 10080: ld r6, [r7 + -0x5]
# CHECK-NEXT: 100a0: call 0x10020 <_start+0x20>
# CHECK-NEXT: 100c0: jmp 0x10000 <_start>

  .data
  .quad  big                      ; R_SAFFRON_64
  .long  small                    ; R_SAFFRON_32 (signed value)
  .quad  big - .                  ; R_SAFFRON_PCREL_DATA64
  .long  _start - .               ; R_SAFFRON_PCREL_DATA32
