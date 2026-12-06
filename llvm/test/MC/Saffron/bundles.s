# RUN: llvm-mc -triple=saffron -show-encoding %s | FileCheck %s
# RUN: llvm-mc -triple=saffron -filetype=obj %s -o %t.o
# RUN: llvm-objdump -dr %t.o | FileCheck --check-prefix=OBJ %s
# RUN: llvm-mc -triple=saffron %s | llvm-mc -triple=saffron -filetype=obj -o %t2.o
# RUN: cmp %t.o %t2.o

# "op || op ..." packs operations into one bundle in execution order: ALU
# operations fill slots 1, 2, 3, a control operation goes in slot 0.

f:
# CHECK: add r3, r4, #5 || mov r6, r3 || ldiu r7, #%lo24(ext) || beq f
# OBJ: add r3, r4, #0x5 || mov r6, r3 || ldiu r7, #0x0 || beq 0x0
# OBJ-NEXT: 0000000000000015: R_SAFFRON_ABS_LO24 ext
  add r3, r4, #5 || mov r6, r3 || ldiu r7, %lo24(ext) || beq f

# A symbol used only by a later slot still gets a relocation at that slot.
# CHECK: ldiu r8, #3 || ldiuh r8, #%hi24(ext+8)
# OBJ: ldiu r8, #0x3 || ldiuh r8, #0x0
# OBJ-NEXT: 000000000000002e: R_SAFFRON_ABS_HI24 ext+0x8
  ldiu r8, #1+2 || ldiuh r8, %hi24(ext+8)

# '||' ends an operand expression; inside parentheses it is logical or.
# CHECK: ldi r9, #1 || ld r10, [r9]
  ldi r9, #(1 || 0) || ld r10, [r9]

# "pred rN" sets the header predicate of the next bundle.
# CHECK: pred r5 %% add r6, r6, #1
# OBJ: pred r5 %% add r6, r6, #0x1
  pred r5
  add r6, r6, #1
# CHECK: pred r15 %% sub r6, r6, #1 || ret
  pred r15 %% sub r6, r6, #1 || ret
# CHECK-NOT: pred
# CHECK: nop
  nop
