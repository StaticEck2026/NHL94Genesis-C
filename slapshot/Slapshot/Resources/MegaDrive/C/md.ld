/* Slapshot Mega Drive C runtime: memory layout of a cartridge. */
OUTPUT_FORMAT("elf32-m68k")
OUTPUT_ARCH(m68k)
ENTRY(_start)

MEMORY
{
	rom (rx) : ORIGIN = 0x000000, LENGTH = 4M
	ram (rwx) : ORIGIN = 0xFF0000, LENGTH = 0xFE00
}

SECTIONS
{
	.text 0x000000 :
	{
		KEEP(*(.text.vectors))
		. = 0x100;
		KEEP(*(.text.header))
		. = 0x200;
		KEEP(*(.text.startup))
		*(.text .text.*)
		*(.rodata .rodata.*)
		. = ALIGN(2);
	} > rom

	.data : AT(LOADADDR(.text) + SIZEOF(.text))
	{
		_data_start = .;
		*(.data .data.*)
		. = ALIGN(2);
		_data_end = .;
	} > ram
	_data_load = LOADADDR(.data);

	.bss (NOLOAD) :
	{
		_bss_start = .;
		*(.bss .bss.* COMMON)
		. = ALIGN(2);
		_bss_end = .;
	} > ram

	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
