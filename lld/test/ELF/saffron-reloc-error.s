# REQUIRES: saffron
# RUN: llvm-mc -filetype=obj -triple=saffron %s -o %t.o
# RUN: not ld.lld %t.o --Ttext=0x10000 --defsym=toobig=0x800000 \
# RUN:   --defsym=odd=0x10010 --defsym=huge=0x1000000000000 -o /dev/null 2>&1 \
# RUN:   | FileCheck %s

# CHECK: error: {{.*}}: relocation R_SAFFRON_IMM24 out of range: 8388608 is not in [-8388608, 8388607]; references 'toobig'
  ldi    r1, #toobig
# CHECK: error: {{.*}}: improper alignment for relocation R_SAFFRON_PCREL32: 0xFFFFFFFFFFFFFFF0 is not aligned to 32 bytes
  beq    odd
# CHECK: error: {{.*}}: relocation R_SAFFRON_ABS_HI24 out of range: 281474976710656 is not in [0, 281474976710655]; references 'huge'
  ldiuh  r1, #%hi24(huge)
