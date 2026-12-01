| Slapshot Mega Drive C runtime: vector table, cartridge header and start-up code.
| GNU as syntax (MIT style), assembled by the module's m68k toolchain.

	.section .text.vectors, "ax"
	.globl	_start
	.long	0x00FFFE00              | initial supervisor stack pointer (top of work RAM, below the reserved area)
	.long	_start                  | initial program counter
	.rept	23
	.long	_md_exception           | vectors 2-24: bus error ... spurious interrupt
	.endr
	.long	_md_exception           | vector 25: level 1 autovector
	.long	_md_exception           | level 2: external interrupt (pad TH)
	.long	_md_exception           | level 3
	.long	_md_hint                | level 4: horizontal interrupt
	.long	_md_exception           | level 5
	.long	_md_vint                | level 6: vertical interrupt
	.long	_md_exception           | level 7
	.rept	32
	.long	_md_exception           | vectors 32-63: TRAP #0-15 and reserved
	.endr

	.section .text.header, "a"
	.ascii	"SEGA MEGA DRIVE "
	.ascii	"(C)SLAP 2026.DEC"
	.ascii	"SLAPSHOT C MODULE                               "
	.ascii	"SLAPSHOT C MODULE                               "
	.ascii	"GM 00000000-00"
	.word	0                       | checksum (not checked)
	.ascii	"J               "
	.long	0x00000000, 0x003FFFFF  | ROM range
	.long	0x00FF0000, 0x00FFFFFF  | RAM range
	.ascii	"            "
	.ascii	"            "
	.ascii	"                                        "
	.ascii	"JUE             "

	.section .text.startup, "ax"
_start:
	move.w	#0x2700, %sr
	| TMSS: write 'SEGA' to $A14000 on consoles that have it (version bits 0-3 non-zero).
	move.b	0xA10001, %d0
	andi.b	#0x0F, %d0
	beq.s	1f
	move.l	#0x53454741, 0xA14000
1:
	| Copy initialised data from ROM to RAM.
	lea	_data_load, %a0
	lea	_data_start, %a1
	lea	_data_end, %a2
2:	cmpa.l	%a2, %a1
	bcc.s	3f
	move.b	(%a0)+, (%a1)+
	bra.s	2b
3:
	| Clear the uninitialised data.
	lea	_bss_start, %a1
	lea	_bss_end, %a2
4:	cmpa.l	%a2, %a1
	bcc.s	5f
	clr.b	(%a1)+
	bra.s	4b
5:
	jsr	md_runtime_init
	jsr	main
6:	stop	#0x2700
	bra.s	6b

_md_vint:
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	jsr	md_runtime_vint
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	rte

_md_hint:
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	jsr	md_runtime_hint
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	rte

| An unexpected exception: stop with the backdrop red, so it is visible.
_md_exception:
	move.w	#0x2700, %sr
	move.l	#0xC0000000, 0xC00004
	move.w	#0x000E, 0xC00000
	move.w	#0x8700, 0xC00004
7:	stop	#0x2700
	bra.s	7b

	.section .note.GNU-stack, "", @progbits
