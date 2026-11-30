/*
 * r3patch kernel plugin layout: one flat blob, entry at offset 0.
 * Linked at RK_BASE; start.S rewrites every doubleword in
 * [__reloc_start, __reloc_end) (.rodata to .opd) whose high word is the
 * marker 0x52335041 to the real load address. tools/kernel_check.py checks
 * after linking that every absolute 64-bit relocation lands in that range.
 * .bss is kept inside the file (LONG(0)) so the loader's plain read gives
 * zeroed memory.
 */
OUTPUT_FORMAT("elf64-powerpc")
OUTPUT_ARCH(powerpc:common64)

RK_BASE = 0x5233504100000000;

ENTRY(_start)

PHDRS {
	blob PT_LOAD FLAGS(7);
}

SECTIONS {
	. = RK_BASE;

	.start : { *(.start) } :blob = 0

	. = ALIGN(32);
	.text : {
		*(.text)
		*(.text.*)
	}
	. = ALIGN(32);
	__reloc_start = .;
	.rodata : {
		*(.rodata)
		*(.rodata.*)
	}
	. = ALIGN(32);
	.data : {
		*(.data)
		*(.data.*)
		*(.sdata)
		*(.sdata.*)
	}
	. = ALIGN(32);
	.bss : {
		*(.sbss)
		*(.sbss.*)
		*(COMMON)
		*(.bss)
		*(.bss.*)
		LONG(0)
	}
	. = ALIGN(32);
	.toc : {
		*(.got)
		*(.toc)
		*(.toc.*)
	}
	. = ALIGN(32);
	.opd : {
		*(.opd)
		*(.opd.*)
	}
	__reloc_end = .;

	/DISCARD/ : {
		*(.comment)
		*(.note.*)
		*(.eh_frame)
		*(.eh_frame_hdr)
	}
}
