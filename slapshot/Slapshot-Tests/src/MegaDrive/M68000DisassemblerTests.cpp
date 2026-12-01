#include <doctest/doctest.h>

#include "Slapshot/MegaDrive/M68000Disassembler.h"
#include "Slapshot/MegaDrive/M68000.h"

#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace Slapshot::MegaDrive;

namespace {

	struct DisassemblyCase
	{
		uint16_t Words[5];
		uint32_t WordCount;
		const char* Text;
	};

	// The instruction words were produced by the GNU assembler (m68k-linux-gnu-as -m68000) from
	// the equivalent source line, assembled at address 0, so the encodings are independent of
	// this code base. A few rows that gas would optimise into another instruction (ADD #imm
	// into ADDI) or cannot assemble (illegal words) were encoded by hand.
	const DisassemblyCase c_Cases[] =
	{
		{ { 0x30FC, 0x1234 }, 2, "move.w  #$1234,(a0)+" },
		{ { 0x1200 }, 1, "move.b  d0,d1" },
		{ { 0x2E0B }, 1, "move.l  a3,d7" },
		{ { 0x3511 }, 1, "move.w  (a1),-(a2)" },
		{ { 0x2F30, 0x1010 }, 2, "move.l  $10(a0,d1.w),-(sp)" },
		{ { 0x2636, 0xA8FC }, 2, "move.l  -$4(a6,a2.l),d3" },
		{ { 0x1038, 0x1234 }, 2, "move.b  ($1234).w,d0" },
		{ { 0x3438, 0x8000 }, 2, "move.w  ($FFFF8000).w,d2" },
		{ { 0x2039, 0x00FF, 0x0000 }, 3, "move.l  ($00FF0000).l,d0" },
		{ { 0x303A, 0x0010 }, 2, "move.w  $000012(pc),d0" },
		{ { 0x303B, 0x30FE }, 2, "move.w  $000000(pc,d3.w),d0" },
		{ { 0x23FC, 0x1234, 0x5678, 0x00FF, 0xFF00 }, 5, "move.l  #$12345678,($00FFFF00).l" },
		{ { 0x1B7C, 0x007F, 0x8000 }, 3, "move.b  #$7F,-$8000(a5)" },
		{ { 0x3940, 0x7FFF }, 2, "move.w  d0,$7FFF(a4)" },
		{ { 0x3240 }, 1, "movea.w d0,a1" },
		{ { 0x2C5F }, 1, "movea.l (sp)+,a6" },
		{ { 0x70FF }, 1, "moveq   #-$1,d0" },
		{ { 0x7E7F }, 1, "moveq   #$7F,d7" },
		{ { 0x7600 }, 1, "moveq   #$0,d3" },
		{ { 0x0000, 0x0012 }, 2, "ori.b   #$12,d0" },
		{ { 0x0050, 0x1234 }, 2, "ori.w   #$1234,(a0)" },
		{ { 0x00A1, 0x1234, 0x5678 }, 3, "ori.l   #$12345678,-(a1)" },
		{ { 0x003C, 0x001F }, 2, "ori     #$1F,ccr" },
		{ { 0x007C, 0x0700 }, 2, "ori     #$0700,sr" },
		{ { 0x0241, 0xFF00 }, 2, "andi.w  #$FF00,d1" },
		{ { 0x023C, 0x00FE }, 2, "andi    #$FE,ccr" },
		{ { 0x027C, 0xF8FF }, 2, "andi    #$F8FF,sr" },
		{ { 0x0482, 0x0000, 0x0001 }, 3, "subi.l  #$00000001,d2" },
		{ { 0x061B, 0x0010 }, 2, "addi.b  #$10,(a3)+" },
		{ { 0x0A68, 0x5555, 0x0010 }, 3, "eori.w  #$5555,$10(a0)" },
		{ { 0x0A3C, 0x0001 }, 2, "eori    #$01,ccr" },
		{ { 0x0A7C, 0x2000 }, 2, "eori    #$2000,sr" },
		{ { 0x0C10, 0x0030 }, 2, "cmpi.b  #$30,(a0)" },
		{ { 0x0C80, 0x0001, 0x0000 }, 3, "cmpi.l  #$00010000,d0" },
		{ { 0x0800, 0x0005 }, 2, "btst    #5,d0" },
		{ { 0x0310 }, 1, "btst    d1,(a0)" },
		{ { 0x033C, 0x0055 }, 2, "btst    d1,#$55" },
		{ { 0x083A, 0x0007, 0x0010 }, 3, "btst    #7,$000014(pc)" },
		{ { 0x0842, 0x001F }, 2, "bchg    #31,d2" },
		{ { 0x0759 }, 1, "bchg    d3,(a1)+" },
		{ { 0x08B8, 0x0000, 0x1000 }, 3, "bclr    #0,($1000).w" },
		{ { 0x0F86 }, 1, "bclr    d7,d6" },
		{ { 0x08E7, 0x0003 }, 2, "bset    #3,-(sp)" },
		{ { 0x01F0, 0x0802 }, 2, "bset    d0,$2(a0,d0.l)" },
		{ { 0x0108, 0x0010 }, 2, "movep.w $10(a0),d0" },
		{ { 0x0349, 0xFFFE }, 2, "movep.l -$2(a1),d1" },
		{ { 0x058A, 0x0000 }, 2, "movep.w d2,$0(a2)" },
		{ { 0x07CB, 0x7FFE }, 2, "movep.l d3,$7FFE(a3)" },
		{ { 0x4000 }, 1, "negx.b  d0" },
		{ { 0x4090 }, 1, "negx.l  (a0)" },
		{ { 0x4241 }, 1, "clr.w   d1" },
		{ { 0x42A7 }, 1, "clr.l   -(sp)" },
		{ { 0x4419 }, 1, "neg.b   (a1)+" },
		{ { 0x4445 }, 1, "neg.w   d5" },
		{ { 0x4680 }, 1, "not.l   d0" },
		{ { 0x4638, 0x0010 }, 2, "not.b   ($0010).w" },
		{ { 0x40C0 }, 1, "move    sr,d0" },
		{ { 0x40E7 }, 1, "move    sr,-(sp)" },
		{ { 0x44C0 }, 1, "move    d0,ccr" },
		{ { 0x44FC, 0x001F }, 2, "move    #$001F,ccr" },
		{ { 0x46D8 }, 1, "move    (a0)+,sr" },
		{ { 0x46FC, 0x2700 }, 2, "move    #$2700,sr" },
		{ { 0x4E68 }, 1, "move    usp,a0" },
		{ { 0x4E61 }, 1, "move    a1,usp" },
		{ { 0x4800 }, 1, "nbcd    d0" },
		{ { 0x4810 }, 1, "nbcd    (a0)" },
		{ { 0x4850 }, 1, "pea     (a0)" },
		{ { 0x487A, 0x0010 }, 2, "pea     $000012(pc)" },
		{ { 0x4879, 0x1234, 0x5678 }, 3, "pea     ($12345678).l" },
		{ { 0x4843 }, 1, "swap    d3" },
		{ { 0x4880 }, 1, "ext.w   d0" },
		{ { 0x48C7 }, 1, "ext.l   d7" },
		{ { 0x48E7, 0xFFFE }, 2, "movem.l d0-d7/a0-a6,-(sp)" },
		{ { 0x4890, 0x0205 }, 2, "movem.w d0/d2/a1,(a0)" },
		{ { 0x4CDF, 0x7FFF }, 2, "movem.l (sp)+,d0-d7/a0-a6" },
		{ { 0x4CA8, 0x8003, 0x0010 }, 3, "movem.w $10(a0),d0/d1/a7" },
		{ { 0x48F8, 0x0038, 0x4000 }, 3, "movem.l d3-d5,($4000).w" },
		{ { 0x4CFA, 0x0300, 0x0004 }, 3, "movem.l $000008(pc),a0/a1" },
		{ { 0x4A00 }, 1, "tst.b   d0" },
		{ { 0x4A58 }, 1, "tst.w   (a0)+" },
		{ { 0x4AA8, 0x0010 }, 2, "tst.l   $10(a0)" },
		{ { 0x4AC0 }, 1, "tas     d0" },
		{ { 0x4AD0 }, 1, "tas     (a0)" },
		{ { 0x4AFC }, 1, "illegal" },
		{ { 0x4E40 }, 1, "trap    #0" },
		{ { 0x4E4F }, 1, "trap    #15" },
		{ { 0x4E56, 0xFFF0 }, 2, "link    a6,#-$10" },
		{ { 0x4E55, 0x0100 }, 2, "link    a5,#$100" },
		{ { 0x4E5E }, 1, "unlk    a6" },
		{ { 0x4E70 }, 1, "reset" },
		{ { 0x4E71 }, 1, "nop" },
		{ { 0x4E72, 0x2000 }, 2, "stop    #$2000" },
		{ { 0x4E73 }, 1, "rte" },
		{ { 0x4E75 }, 1, "rts" },
		{ { 0x4E76 }, 1, "trapv" },
		{ { 0x4E77 }, 1, "rtr" },
		{ { 0x4E90 }, 1, "jsr     (a0)" },
		{ { 0x4EB9, 0x0012, 0x3456 }, 3, "jsr     ($00123456).l" },
		{ { 0x4EBA, 0x0010 }, 2, "jsr     $000012(pc)" },
		{ { 0x4ED1 }, 1, "jmp     (a1)" },
		{ { 0x4EFB, 0x0820 }, 2, "jmp     $000022(pc,d0.l)" },
		{ { 0x4EF8, 0x0200 }, 2, "jmp     ($0200).w" },
		{ { 0x4190 }, 1, "chk.w   (a0),d0" },
		{ { 0x43BC, 0x0010 }, 2, "chk.w   #$0010,d1" },
		{ { 0x43D0 }, 1, "lea     (a0),a1" },
		{ { 0x45F0, 0x0010 }, 2, "lea     $10(a0,d0.w),a2" },
		{ { 0x4FF9, 0x00FF, 0x0000 }, 3, "lea     ($00FF0000).l,sp" },
		{ { 0x5040 }, 1, "addq.w  #8,d0" },
		{ { 0x5288 }, 1, "addq.l  #1,a0" },
		{ { 0x5610 }, 1, "addq.b  #3,(a0)" },
		{ { 0x5549 }, 1, "subq.w  #2,a1" },
		{ { 0x51A7 }, 1, "subq.l  #8,-(sp)" },
		{ { 0x50C0 }, 1, "st      d0" },
		{ { 0x51D0 }, 1, "sf      (a0)" },
		{ { 0x52C1 }, 1, "shi     d1" },
		{ { 0x53C1 }, 1, "sls     d1" },
		{ { 0x54C1 }, 1, "scc     d1" },
		{ { 0x55C1 }, 1, "scs     d1" },
		{ { 0x56C1 }, 1, "sne     d1" },
		{ { 0x57C1 }, 1, "seq     d1" },
		{ { 0x58C1 }, 1, "svc     d1" },
		{ { 0x59C1 }, 1, "svs     d1" },
		{ { 0x5AC1 }, 1, "spl     d1" },
		{ { 0x5BC1 }, 1, "smi     d1" },
		{ { 0x5CC1 }, 1, "sge     d1" },
		{ { 0x5DC1 }, 1, "slt     d1" },
		{ { 0x5EC1 }, 1, "sgt     d1" },
		{ { 0x5FE8, 0x0010 }, 2, "sle     $10(a0)" },
		{ { 0x51C8, 0xFFFA }, 2, "dbf     d0,$FFFFFC" },
		{ { 0x56C9, 0x000E }, 2, "dbne    d1,$000010" },
		{ { 0x50CA, 0x0000 }, 2, "dbt     d2,$000002" },
		{ { 0x600E }, 1, "bra.s   $000010" },
		{ { 0x6000, 0x0FFE }, 2, "bra.w   $001000" },
		{ { 0x61EE }, 1, "bsr.s   $FFFFF0" },
		{ { 0x6100, 0x7FFC }, 2, "bsr.w   $007FFE" },
		{ { 0x660E }, 1, "bne.s   $000010" },
		{ { 0x6700, 0xFEFE }, 2, "beq.w   $FFFF00" },
		{ { 0x6202 }, 1, "bhi.s   $000004" },
		{ { 0x6302 }, 1, "bls.s   $000004" },
		{ { 0x6402 }, 1, "bcc.s   $000004" },
		{ { 0x6502 }, 1, "bcs.s   $000004" },
		{ { 0x6802 }, 1, "bvc.s   $000004" },
		{ { 0x6902 }, 1, "bvs.s   $000004" },
		{ { 0x6A02 }, 1, "bpl.s   $000004" },
		{ { 0x6B02 }, 1, "bmi.s   $000004" },
		{ { 0x6C02 }, 1, "bge.s   $000004" },
		{ { 0x6D02 }, 1, "blt.s   $000004" },
		{ { 0x6E02 }, 1, "bgt.s   $000004" },
		{ { 0x6F02 }, 1, "ble.s   $000004" },
		{ { 0x8200 }, 1, "or.b    d0,d1" },
		{ { 0x8250 }, 1, "or.w    (a0),d1" },
		{ { 0x8390 }, 1, "or.l    d1,(a0)" },
		{ { 0x80BC, 0x1234, 0x5678 }, 3, "or.l    #$12345678,d0" },
		{ { 0x80C1 }, 1, "divu.w  d1,d0" },
		{ { 0x84FC, 0x0010 }, 2, "divu.w  #$0010,d2" },
		{ { 0x87D8 }, 1, "divs.w  (a0)+,d3" },
		{ { 0x8300 }, 1, "sbcd    d0,d1" },
		{ { 0x8308 }, 1, "sbcd    -(a0),-(a1)" },
		{ { 0x9200 }, 1, "sub.b   d0,d1" },
		{ { 0x9248 }, 1, "sub.w   a0,d1" },
		{ { 0x9398 }, 1, "sub.l   d1,(a0)+" },
		{ { 0x90BC, 0x0000, 0x0010 }, 3, "sub.l   #$00000010,d0" },
		{ { 0x92C0 }, 1, "suba.w  d0,a1" },
		{ { 0x95FC, 0x0000, 0x0100 }, 3, "suba.l  #$00000100,a2" },
		{ { 0x9300 }, 1, "subx.b  d0,d1" },
		{ { 0x9388 }, 1, "subx.l  -(a0),-(a1)" },
		{ { 0xB200 }, 1, "cmp.b   d0,d1" },
		{ { 0xB248 }, 1, "cmp.w   a0,d1" },
		{ { 0xB290 }, 1, "cmp.l   (a0),d1" },
		{ { 0xB0FC, 0x0010 }, 2, "cmpa.w  #$0010,a0" },
		{ { 0xB3C0 }, 1, "cmpa.l  d0,a1" },
		{ { 0xB308 }, 1, "cmpm.b  (a0)+,(a1)+" },
		{ { 0xBD8F }, 1, "cmpm.l  (sp)+,(a6)+" },
		{ { 0xB101 }, 1, "eor.b   d0,d1" },
		{ { 0xB550 }, 1, "eor.w   d2,(a0)" },
		{ { 0xB7A9, 0x0010 }, 2, "eor.l   d3,$10(a1)" },
		{ { 0xC200 }, 1, "and.b   d0,d1" },
		{ { 0xC258 }, 1, "and.w   (a0)+,d1" },
		{ { 0xC3A0 }, 1, "and.l   d1,-(a0)" },
		{ { 0xC0C1 }, 1, "mulu.w  d1,d0" },
		{ { 0xC5D0 }, 1, "muls.w  (a0),d2" },
		{ { 0xC300 }, 1, "abcd    d0,d1" },
		{ { 0xC308 }, 1, "abcd    -(a0),-(a1)" },
		{ { 0xC141 }, 1, "exg     d0,d1" },
		{ { 0xC149 }, 1, "exg     a0,a1" },
		{ { 0xC189 }, 1, "exg     d0,a1" },
		{ { 0xD200 }, 1, "add.b   d0,d1" },
		{ { 0xD248 }, 1, "add.w   a0,d1" },
		{ { 0xD3B8, 0x1000 }, 2, "add.l   d1,($1000).w" },
		{ { 0xD0BC, 0x0000, 0x0010 }, 3, "add.l   #$00000010,d0" },
		{ { 0xD2D0 }, 1, "adda.w  (a0),a1" },
		{ { 0xD1C0 }, 1, "adda.l  d0,a0" },
		{ { 0xD340 }, 1, "addx.w  d0,d1" },
		{ { 0xD70A }, 1, "addx.b  -(a2),-(a3)" },
		{ { 0xE740 }, 1, "asl.w   #3,d0" },
		{ { 0xE001 }, 1, "asr.b   #8,d1" },
		{ { 0xE3A8 }, 1, "lsl.l   d1,d0" },
		{ { 0xE24A }, 1, "lsr.w   #1,d2" },
		{ { 0xE513 }, 1, "roxl.b  #2,d3" },
		{ { 0xE8B5 }, 1, "roxr.l  d4,d5" },
		{ { 0xE95E }, 1, "rol.w   #4,d6" },
		{ { 0xE09F }, 1, "ror.l   #8,d7" },
		{ { 0xE1D0 }, 1, "asl.w   (a0)" },
		{ { 0xE0D8 }, 1, "asr.w   (a0)+" },
		{ { 0xE3E0 }, 1, "lsl.w   -(a0)" },
		{ { 0xE2E8, 0x0010 }, 2, "lsr.w   $10(a0)" },
		{ { 0xE5F8, 0x1000 }, 2, "roxl.w  ($1000).w" },
		{ { 0xE4D1 }, 1, "roxr.w  (a1)" },
		{ { 0xE7F0, 0x0002 }, 2, "rol.w   $2(a0,d0.w)" },
		{ { 0xE6F9, 0x1234, 0x5678 }, 3, "ror.w   ($12345678).l" },
		{ { 0xA123 }, 1, "dc.w    $A123" },
		{ { 0xF001 }, 1, "dc.w    $F001" },
		{ { 0x4E74 }, 1, "dc.w    $4E74" },
		{ { 0x42C0 }, 1, "dc.w    $42C0" },
		{ { 0x4A48 }, 1, "dc.w    $4A48" },
		{ { 0x49C0 }, 1, "dc.w    $49C0" },
		{ { 0x0E10 }, 1, "dc.w    $0E10" },
		{ { 0x7100 }, 1, "dc.w    $7100" },
		{ { 0x1048 }, 1, "dc.w    $1048" },
	};

	M68000Instruction Disassemble(const std::vector<uint16_t>& words, uint32_t address = 0)
	{
		return DisassembleM68000([&](uint32_t wordAddress) -> uint16_t
		{
			const uint32_t index = ((wordAddress - address) & 0xFFFFFF) / 2;
			return index < words.size() ? words[index] : 0x4E71;
		}, address);
	}

}

TEST_CASE("M68000 disassembler reproduces the source of instructions assembled by GNU as")
{
	for (const DisassemblyCase& testCase : c_Cases)
	{
		const std::vector<uint16_t> words(testCase.Words, testCase.Words + testCase.WordCount);
		const M68000Instruction instruction = Disassemble(words);
		CAPTURE(testCase.Text);
		CHECK(instruction.Text == testCase.Text);
		const bool isData = std::string(testCase.Text).rfind("dc.w", 0) == 0;
		CHECK(instruction.Length == (isData ? 2 : testCase.WordCount * 2));
	}
}

TEST_CASE("M68000 disassembler resolves branch and PC-relative targets from the instruction address")
{
	CHECK(Disassemble({ 0x6600, 0x0100 }, 0x001000).Text == "bne.w   $001102");
	CHECK(Disassemble({ 0x60FE }, 0x00FF00).Text == "bra.s   $00FF00");
	CHECK(Disassemble({ 0x51C8, 0xFFFC }, 0x002000).Text == "dbf     d0,$001FFE");
	CHECK(Disassemble({ 0x41FA, 0x0010 }, 0x004000).Text == "lea     $004012(pc),a0");
	CHECK(Disassemble({ 0x303B, 0x10FE }, 0x004000).Text == "move.w  $004000(pc,d1.w),d0");
	// Targets wrap inside the 24-bit address space.
	CHECK(Disassemble({ 0x6000, 0x0010 }, 0xFFFFF8).Text == "bra.w   $00000A");
}

TEST_CASE("M68000 disassembler reads only the words of the instruction")
{
	std::vector<uint32_t> addresses;
	const auto read = [&](uint32_t address) -> uint16_t
	{
		addresses.push_back(address);
		static const uint16_t c_Words[] = { 0x23FC, 0x1234, 0x5678, 0x00FF, 0x0000 };	// move.l #$12345678,($00FF0000).l
		return c_Words[(address - 0x100) / 2];
	};
	const M68000Instruction instruction = DisassembleM68000(read, 0x100);
	CHECK(instruction.Text == "move.l  #$12345678,($00FF0000).l");
	CHECK(instruction.Length == 10);
	CHECK(addresses == std::vector<uint32_t>{ 0x100, 0x102, 0x104, 0x106, 0x108 });
}

TEST_CASE("M68000 disassembler agrees with GNU objdump on the length and validity of all 65536 opcodes")
{
	// OpcodeLengths.bin is written by tools/GenerateM68000Vectors.py from objdump -m68000 output
	// (each opcode followed by NOP words). 0 marks words that are not MC68000 instructions.
	std::ifstream file(std::string(SS_TEST_DATA_DIR) + "/M68000/OpcodeLengths.bin", std::ios::binary);
	const std::vector<uint8_t> lengths((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	REQUIRE(lengths.size() == 65536);

	uint32_t lengthMismatches = 0;
	uint32_t validityMismatches = 0;
	uint32_t coreMismatches = 0;
	uint32_t validCount = 0;
	uint32_t firstBad = 0;
	for (uint32_t opcode = 0; opcode < 65536; opcode++)
	{
		const M68000Instruction instruction = Disassemble({ static_cast<uint16_t>(opcode) });
		const bool isData = instruction.Text.rfind("dc.w", 0) == 0;
		// ILLEGAL has a mnemonic but is, by definition, not an executable instruction.
		const bool valid = !isData && opcode != 0x4AFC;
		const bool expectedValid = lengths[opcode] != 0;
		bool bad = false;
		if (valid != expectedValid)
		{
			validityMismatches++;
			bad = true;
		}
		else if (valid && instruction.Length != lengths[opcode])
		{
			lengthMismatches++;
			bad = true;
		}
		if (M68000::IsValidOpcode(static_cast<uint16_t>(opcode)) != expectedValid)
		{
			coreMismatches++;
			bad = true;
		}
		if (bad && firstBad == 0)
			firstBad = opcode;
		if (expectedValid)
			validCount++;
	}
	CAPTURE(firstBad);
	CHECK(validityMismatches == 0);
	CHECK(lengthMismatches == 0);
	CHECK(coreMismatches == 0);
	CHECK(validCount == 45815);
}
