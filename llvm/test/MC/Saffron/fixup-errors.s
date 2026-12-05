# RUN: not llvm-mc -triple=saffron -filetype=obj %s -o /dev/null 2>&1 | FileCheck %s

# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: branch target is not a multiple of 32 bytes
beq .+16
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: branch target out of range
bra far
.space 0x80000000
far:
nop
