# RUN: not llvm-mc -triple=saffron %s -o /dev/null 2>&1 | FileCheck %s

# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: immediate must be in [-8388608, 8388607]
add r1, r2, #8388608
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: immediate must be in [-8388608, 8388607]
ldi r1, #-8388609
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: immediate must be in [-8388608, 16777215]
ldiu r1, #16777216
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: immediate must be a constant in [0, 255]
trap #256
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: immediate must be a constant in [0, 255]
trap #sym
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: immediate must be a constant in [0, 16777215]
syscall #0x1000000
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: branch target must be a label or an expression using '.'
beq 64
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: too few operands for instruction
add r1, r2
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: invalid operand for instruction
fadd r1, r2, r3
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: invalid operand for instruction
fld r1, [r2]
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: expected base register
ld r1, [f2x]
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: unrecognized instruction mnemonic
foo r1
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: 'pred' is not supported yet
pred r3
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: unrecognized instruction mnemonic, did you mean: add.32?
add.24 r1, r2, r3
# CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: unknown specifier, expected %lo24 or %hi24
ldiu r1, #%lo(x)
