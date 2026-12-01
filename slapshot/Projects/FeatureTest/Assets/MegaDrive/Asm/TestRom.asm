; Slapshot test cartridge. Exercises the 68000, both interrupts, the VDP, the pads, the Z80 and
; the YM2612 so the emulated console can be checked end to end.
;
; Work RAM layout (read by the tests):
FrameCounter	equ	$FF0000	; long: incremented by the vertical interrupt
PadState	equ	$FF0004	; word: last pad 1 byte read (TH high << 8 | TH low)
MainLoops	equ	$FF0008	; long: passes of the main loop
HintLines	equ	$FF000C	; word: horizontal interrupts taken this frame
Z80Ready	equ	$FF000E	; byte: copied from Z80 RAM $1000 every frame

VdpData		equ	$C00000
VdpControl	equ	$C00004

	org	0
	dc.l	$00FFFE00	; stack
	dc.l	Start
	dcb.l	26,Exception
	dc.l	HInt		; level 4
	dc.l	Exception
	dc.l	VInt		; level 6
	dc.l	Exception
	dcb.l	32,Exception

	org	$100
	dc.b	"SEGA MEGA DRIVE "
	dc.b	"(C)SLAP 2026.DEC"
	dc.b	"SLAPSHOT TEST ROM                               "
	dc.b	"SLAPSHOT TEST ROM                               "
	dc.b	"GM 00000000-00"
	dc.w	0
	dc.b	"J               "
	dc.l	0,$7FFFF
	dc.l	$FF0000,$FFFFFF
	dc.b	"RA",$F8,$20
	dc.l	$200001,$203FFF
	dcb.b	12,' '
	dcb.b	40,' '
	dc.b	"JUE             "

Start:
	move.w	#$2700,sr
	lea	$FF0000,a0
	move.w	#$3FFF,d0
.clear:	clr.l	(a0)+
	dbf	d0,.clear

	; VDP registers
	lea	VdpRegisters(pc),a0
	moveq	#VdpRegistersEnd-VdpRegisters-1,d0
	move.w	#$8000,d1
.regs:	move.b	(a0)+,d1
	move.w	d1,VdpControl
	add.w	#$100,d1
	dbf	d0,.regs

	; Palette: colour 0 = blue (backdrop), colour 1 = red (used by the H interrupt)
	move.l	#$C0000000,VdpControl
	move.w	#$0E00,VdpData
	move.w	#$000E,VdpData

	; Z80: hold it, copy its program, release it
	move.w	#$100,$A11100
	move.w	#$100,$A11200
.wait:	btst	#0,$A11100
	bne.s	.wait
	lea	Z80Program(pc),a0
	lea	$A00000,a1
	move.w	#Z80ProgramEnd-Z80Program-1,d0
.copy:	move.b	(a0)+,(a1)+
	dbf	d0,.copy
	move.w	#0,$A11200
	move.w	#0,$A11100
	move.w	#$100,$A11200

	; Pads: TH an output on port 1
	move.b	#$40,$A10009
	move.b	#$40,$A10003

	move.w	#$2000,sr
MainLoop:
	addq.l	#1,MainLoops
	move.b	#$00,$A10003
	nop
	nop
	move.b	$A10003,d0
	move.b	#$40,$A10003
	nop
	nop
	move.b	$A10003,d1
	lsl.w	#8,d1
	move.b	d0,d1
	move.w	d1,PadState
	bra.s	MainLoop

VInt:
	addq.l	#1,FrameCounter
	clr.w	HintLines
	; Copy the Z80's flag (bus request around the access).
	move.w	#$100,$A11100
.vwait:	btst	#0,$A11100
	bne.s	.vwait
	move.b	$A01000,Z80Ready
	move.w	#0,$A11100
	; Backdrop back to colour 0 for the top of the next frame
	move.w	#$8700,VdpControl
	rte

HInt:
	addq.w	#1,HintLines
	; Below the 100th line the backdrop becomes colour 1 (a raster split).
	cmp.w	#100,HintLines
	bne.s	.done
	move.w	#$8701,VdpControl
.done:
	rte

Exception:
	move.w	#$2700,sr
.halt:	bra.s	.halt

VdpRegisters:
	dc.b	$14		; 0: H interrupt on
	dc.b	$74		; 1: display, V interrupt, DMA, mode 5
	dc.b	$30		; 2: plane A $C000
	dc.b	$2C		; 3: window $B000
	dc.b	$07		; 4: plane B $E000
	dc.b	$78		; 5: sprites $F000
	dc.b	$00
	dc.b	$00		; 7: backdrop colour 0
	dc.b	$00,$00
	dc.b	$00		; 10: H interrupt every line
	dc.b	$00		; 11
	dc.b	$81		; 12: H40
	dc.b	$3F		; 13: hscroll $FC00
	dc.b	$00
	dc.b	$02		; 15: increment 2
	dc.b	$01		; 16: 64x32
	dc.b	$00,$00
VdpRegistersEnd:
	even

Z80Program:
	incbin	"TestZ80.bin"
Z80ProgramEnd:
	even
