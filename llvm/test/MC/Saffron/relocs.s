# Relocations from docs/abi.md §6. ALU-slot relocations point at the first
# byte of slot 1 (bundle + 7); control targets point at the bundle start.
# RUN: llvm-mc -triple=saffron -filetype=obj %s -o %t.o
# RUN: llvm-readobj -h -r %t.o | FileCheck %s
# RUN: llvm-objdump -d %t.o | FileCheck --check-prefix=DIS %s

# CHECK:      Class: 64-bit
# CHECK:      DataEncoding: LittleEndian
# CHECK:      Machine: EM_SAFFRON (0x5AF0)
# CHECK:      Section ({{[0-9]+}}) .rela.text {
# CHECK-NEXT:   0x7 R_SAFFRON_ABS_LO24 ext_data 0x0
# CHECK-NEXT:   0x27 R_SAFFRON_ABS_HI24 ext_data 0x0
# CHECK-NEXT:   0x47 R_SAFFRON_IMM24 ext_small 0x0
# CHECK-NEXT:   0x67 R_SAFFRON_IMM24 ext_small 0x4
# CHECK-NEXT:   0x87 R_SAFFRON_IMM24 ext_off 0x0
# CHECK-NEXT:   0xA7 R_SAFFRON_IMM24 ext_off 0x0
# CHECK-NEXT:   0xC0 R_SAFFRON_PCREL32 ext_func 0x0
# CHECK-NEXT:   0x100 R_SAFFRON_PCREL32 ext_func 0x20
# CHECK-NEXT: }
# CHECK:      Section ({{[0-9]+}}) .rela.data {
# CHECK-NEXT:   0x0 R_SAFFRON_64 ext_data 0x0
# CHECK-NEXT:   0x8 R_SAFFRON_32 ext_data 0x0
# CHECK-NEXT:   0xC R_SAFFRON_PCREL_DATA64 ext_data 0x0
# CHECK-NEXT:   0x14 R_SAFFRON_PCREL_DATA32 start 0x0
# CHECK-NEXT: }

# A branch inside the section and constant %lo24/%hi24 resolve at assembly
# time.
# DIS:      e0: {{.*}} beq 0x120 <local>
# DIS:      120: {{.*}} ldiu r3, #0x789abc
# DIS-NEXT: 140: {{.*}} ldiuh r3, #0x123456

	.text
	.globl	start
start:
	ldiu	r3, #%lo24(ext_data)
	ldiuh	r3, #%hi24(ext_data)
	ldi	r4, #ext_small
	add	r5, r5, #ext_small+4
	ld	r6, [r7 + ext_off]
	st.8	[r7 + ext_off], r6
	call	ext_func
	beq	local
	jmp	ext_func+32
local:
	ldiu	r3, #%lo24(0x123456789abc)
	ldiuh	r3, #%hi24(0x123456789abc)
	ret
	.data
	.quad	ext_data
	.long	ext_data
	.quad	ext_data - .
	.long	start - .
