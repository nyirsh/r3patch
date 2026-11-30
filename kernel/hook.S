# r3patch kernel plugin - hook trampolines.
#
# A hooked lv2 function F starts with "b <stub>" (written by main.c). The
# stub saves r3-r10 into an array, calls the C handler with a pointer to it
# (the handler may change entries, e.g. replace the path argument), puts the
# registers back and continues into F:
#
#   <stub>_orig[0]  F's first instruction, relocated if it is a relative
#                   branch (Cobra/Mamba's own hook on the same function)
#   <stub>_orig[1]  b F+4
#
# So our handler runs first and Cobra's hook, if any, still runs after it.
# The handlers run with our TOC (<stub>_toc, filled in by main.c); r2 is
# back to the kernel's when F continues. r0, r11 and r12 are scratch at a
# function entry in the ELFv1 ABI; r11 is left alone anyway.

	.set	FRAME, 0xC0

	.macro HOOK name, handler
	.section .text.\name,"ax",@progbits
	.align 3
	.globl \name\()_stub
\name\()_stub:
	stdu	%r1, -FRAME(%r1)
	mflr	%r0
	std	%r0, 0xB0(%r1)
	std	%r2, 0xB8(%r1)		# not 0x28: a linker stub could use that
	std	%r3, 0x70(%r1)
	std	%r4, 0x78(%r1)
	std	%r5, 0x80(%r1)
	std	%r6, 0x88(%r1)
	std	%r7, 0x90(%r1)
	std	%r8, 0x98(%r1)
	std	%r9, 0xA0(%r1)
	std	%r10, 0xA8(%r1)
	bcl	20, 31, 1f
1:	mflr	%r12
	ld	%r2, (\name\()_toc - 1b)(%r12)
	addi	%r3, %r1, 0x70
	bl	\handler
	nop
	ld	%r2, 0xB8(%r1)
	ld	%r3, 0x70(%r1)
	ld	%r4, 0x78(%r1)
	ld	%r5, 0x80(%r1)
	ld	%r6, 0x88(%r1)
	ld	%r7, 0x90(%r1)
	ld	%r8, 0x98(%r1)
	ld	%r9, 0xA0(%r1)
	ld	%r10, 0xA8(%r1)
	ld	%r0, 0xB0(%r1)
	mtlr	%r0
	addi	%r1, %r1, FRAME
	.globl \name\()_orig
\name\()_orig:
	trap				# replaced by F's first instruction
	trap				# replaced by "b F+4"
	.align 3
	.globl \name\()_toc
\name\()_toc:
	.quad	0
	.endm

	HOOK rk_open_path, rk_on_open_path
	HOOK rk_load_process, rk_on_load_process
