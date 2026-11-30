# r3patch kernel plugin - entry point.
#
# Cobra (and Mamba) load a kernel plugin by reading the file into lv2 heap
# memory at whatever address the allocator returns and calling its first
# byte with r2 = the kernel's TOC (modulespatch.c, load_plugin_kernel). So
# the blob relocates itself, the way Mamba's stage2 does when it is loaded
# as a kernel plugin:
#
#   kernel.ld links everything at RK_BASE (low 32 bits zero, high 32 bits
#   a marker). Every doubleword between __reloc_start and __reloc_end whose
#   high word is the marker is a link-time address (TOC entries, function
#   descriptors, pointers in data); the load delta is added to it.
#   Code uses only relative branches and TOC-relative addressing, so it runs
#   anywhere once that is done.
#
# Then main is called as rk_main(kernel_toc), with our own TOC in r2.

	.set	RK_MARKER, 0x52335041		# "R3PA", see kernel.ld

	.section .start,"ax",@progbits
	.align 3
	.globl _start
_start:
	mflr	%r0
	std	%r0, 0x10(%r1)
	stdu	%r1, -0x80(%r1)
	std	%r2, 0x28(%r1)

	bl	1f
0:	.quad	0b			# link-time addresses, read (not relocated)
	.quad	__reloc_start
	.quad	__reloc_end
	.quad	.TOC.@tocbase		# the linker's TOC base, not a guess
1:	mflr	%r9			# runtime address of 0b
	ld	%r4, 0(%r9)
	subf	%r8, %r4, %r9		# r8 = delta = runtime - link

	lis	%r6, RK_MARKER@h
	ori	%r6, %r6, RK_MARKER@l

	ld	%r4, 8(%r9)		# __reloc_start
	ld	%r5, 16(%r9)		# __reloc_end
	subf.	%r5, %r4, %r5
	beq	4f
	srdi.	%r5, %r5, 3
	beq	4f
	mtctr	%r5
	add	%r4, %r4, %r8
2:	ld	%r5, 0(%r4)
	srdi	%r7, %r5, 32
	cmpw	%r7, %r6
	bne	3f
	add	%r5, %r5, %r8
	std	%r5, 0(%r4)
3:	addi	%r4, %r4, 8
	bdnz	2b
4:
	mr	%r3, %r2		# kernel TOC as the argument
	ld	%r4, 24(%r9)		# .TOC.
	add	%r2, %r4, %r8		# our TOC
	bl	rk_main
	nop

	ld	%r2, 0x28(%r1)
	addi	%r1, %r1, 0x80
	ld	%r0, 0x10(%r1)
	mtlr	%r0
	blr
