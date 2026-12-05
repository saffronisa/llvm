# REQUIRES: saffron
# RUN: llvm-mc -filetype=obj -triple=saffron %s -o %t.o
# RUN: ld.lld -m elf64saffron %t.o -o %t1
# RUN: llvm-readobj -h %t1 | FileCheck %s
# RUN: echo 'OUTPUT_FORMAT("elf64-saffron") SECTIONS { . = 0xF0000; .text : { *(.text) } }' > %t.lds
# RUN: ld.lld -T %t.lds %t.o -o %t2
# RUN: llvm-readobj -h %t2 | FileCheck %s
# RUN: llvm-objdump -d --no-show-raw-insn %t2 | FileCheck --check-prefix=DIS %s

# CHECK: Class: 64-bit
# CHECK: DataEncoding: LittleEndian
# CHECK: Machine: EM_SAFFRON (0x5AF0)

## Code sections are 32-byte aligned (one bundle).
# DIS: f0000: hlt

  .text
  .globl _start
_start:
  hlt
