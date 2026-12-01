#include <doctest/doctest.h>

#include "Slapshot/MegaDrive/Assembler/M68000Assembler.h"

#include <string>
#include <string_view>
#include <vector>

using namespace Slapshot::MegaDrive;

namespace {

	std::string Hex(const std::vector<uint8_t>& bytes)
	{
		static const char* c_Digits = "0123456789ABCDEF";
		std::string text;
		for (uint8_t byte : bytes)
		{
			text.push_back(c_Digits[byte >> 4]);
			text.push_back(c_Digits[byte & 15]);
		}
		return text;
	}

	AssemblyResult Assemble(std::string_view source, const AssemblerOptions& options = {})
	{
		return M68000Assembler().AssembleSource(source, "test.asm", options);
	}

	// Assembles source and returns the image as hex, or "ERROR: <first error>" when it fails.
	std::string Bytes(std::string_view source, const AssemblerOptions& options = {})
	{
		AssemblyResult result = Assemble(source, options);
		for (const AssemblerDiagnostic& diagnostic : result.Diagnostics)
		{
			if (diagnostic.Severity == DiagnosticSeverity::Error)
				return "ERROR: " + diagnostic.Message;
		}
		return Hex(result.Binary);
	}

	bool HasDiagnostic(const AssemblyResult& result, DiagnosticSeverity severity, std::string_view text, uint32_t line = 0)
	{
		for (const AssemblerDiagnostic& diagnostic : result.Diagnostics)
		{
			if (diagnostic.Severity == severity && diagnostic.Message.find(text) != std::string::npos && (line == 0 || diagnostic.Line == line))
				return true;
		}
		return false;
	}

	struct Encoding
	{
		const char* Source;
		const char* Expected;
		// '-' default options, 'Q' quick-form optimisations, 'Z' zero-displacement optimisation
		char Options;
	};

	// Each instruction is assembled between a label BACK (address 0) and a NOP followed by the label FWD.
	// The encodings were written from the MC68000 opcode maps and cross-checked with GNU as where GNU as
	// accepts the same syntax (see tools/AssemblerDifferential.py for the bulk comparison).
	const Encoding c_Encodings[] =
	{
		{ "move.w d0,d1", "3200", '-' },
		{ "move.b (a0)+,-(a1)", "1318", '-' },
		{ "move.l #$12345678,d7", "2E3C12345678", '-' },
		{ "move.w #$8F02,($C00004).l", "33FC8F0200C00004", '-' },
		{ "move.w d0,($FFFF8000).w", "31C08000", '-' },
		{ "move.w d0,$FFFF8000", "31C08000", '-' },
		{ "move.w d0,$FF0000", "33C000FF0000", '-' },
		{ "move.l 8(a0,d1.w),d2", "24301008", '-' },
		{ "move.l (8,a0,d1.l),d2", "24301808", '-' },
		{ "move.w $10(a6),d3", "362E0010", '-' },
		{ "movea.l (a0),a1", "2250", '-' },
		{ "move.l d0,a1", "2240", '-' },
		{ "move.w sr,d0", "40C0", '-' },
		{ "move.w d0,sr", "46C0", '-' },
		{ "move.b d0,ccr", "44C0", '-' },
		{ "move.l usp,a0", "4E68", '-' },
		{ "move.l a0,usp", "4E60", '-' },
		{ "moveq #-1,d0", "70FF", '-' },
		{ "moveq #$7F,d7", "7E7F", '-' },
		{ "movem.l d0-d3/a0-a2,-(sp)", "48E7F0E0", '-' },
		{ "movem.l (sp)+,d0-d3/a0-a2", "4CDF070F", '-' },
		{ "movem.w d0/d1,$10(a0)", "48A800030010", '-' },
		{ "movep.w d0,4(a1)", "01890004", '-' },
		{ "movep.l 4(a1),d0", "01490004", '-' },
		{ "add.w d1,d2", "D441", '-' },
		{ "add.w d1,(a2)", "D352", '-' },
		{ "add.l #$10,d0", "068000000010", '-' },
		{ "add.w #4,a0", "D0FC0004", '-' },
		{ "adda.l d0,a1", "D3C0", '-' },
		{ "addq.w #8,d0", "5040", '-' },
		{ "addq.l #1,a0", "5288", '-' },
		{ "addx.l d1,d2", "D581", '-' },
		{ "addx.b -(a1),-(a2)", "D509", '-' },
		{ "sub.b (a0),d0", "9010", '-' },
		{ "subi.w #$100,d0", "04400100", '-' },
		{ "subq.b #1,(a0)", "5310", '-' },
		{ "suba.w d0,a0", "90C0", '-' },
		{ "and.w #$FF,d0", "024000FF", '-' },
		{ "andi.b #$F,(a0)", "0210000F", '-' },
		{ "andi #$FE,ccr", "023C00FE", '-' },
		{ "andi #$F8FF,sr", "027CF8FF", '-' },
		{ "or.l d0,(a0)", "8190", '-' },
		{ "ori #$700,sr", "007C0700", '-' },
		{ "eor.w d0,d1", "B141", '-' },
		{ "eori.w #$FFFF,d0", "0A40FFFF", '-' },
		{ "cmp.w d0,d1", "B240", '-' },
		{ "cmp.w #5,d0", "0C400005", '-' },
		{ "cmpi.w #5,4(a0)", "0C6800050004", '-' },
		{ "cmpa.l a0,a1", "B3C8", '-' },
		{ "cmp.l a0,a1", "B3C8", '-' },
		{ "cmpm.b (a0)+,(a1)+", "B308", '-' },
		{ "cmp.b (a0)+,(a1)+", "B308", '-' },
		{ "clr.l d0", "4280", '-' },
		{ "neg.w (a0)", "4450", '-' },
		{ "negx.b d0", "4000", '-' },
		{ "not.w d0", "4640", '-' },
		{ "tst.b ($A10001).l", "4A3900A10001", '-' },
		{ "tas (a0)", "4AD0", '-' },
		{ "nbcd d0", "4800", '-' },
		{ "st d0", "50C0", '-' },
		{ "sne (a0)", "56D0", '-' },
		{ "asl.w #2,d0", "E540", '-' },
		{ "asr.l d1,d2", "E2A2", '-' },
		{ "lsl.w (a0)", "E3D0", '-' },
		{ "lsr.b #8,d0", "E008", '-' },
		{ "rol.w #1,d0", "E358", '-' },
		{ "ror.l d0,d1", "E0B9", '-' },
		{ "roxl.w #1,d0", "E350", '-' },
		{ "roxr.w (a1)", "E4D1", '-' },
		{ "asl.w d0", "E340", '-' },
		{ "btst #7,d0", "08000007", '-' },
		{ "btst #0,(a0)", "08100000", '-' },
		{ "btst d1,(a0)", "0310", '-' },
		{ "bset #3,$10(a0)", "08E800030010", '-' },
		{ "bclr d0,d1", "0181", '-' },
		{ "bchg #31,d0", "0840001F", '-' },
		{ "bra.s BACK", "60FE", '-' },
		{ "bra.w BACK", "6000FFFE", '-' },
		{ "bra BACK", "60FE", '-' },
		{ "bra FWD", "60000004", '-' },
		{ "bne.s FWD", "6602", '-' },
		{ "beq.b FWD", "6702", '-' },
		{ "bhs.s FWD", "6402", '-' },
		{ "blo.s FWD", "6502", '-' },
		{ "bsr.w FWD", "61000004", '-' },
		{ "dbf d0,BACK", "51C8FFFE", '-' },
		{ "dbra d1,BACK", "51C9FFFE", '-' },
		{ "dbne d2,BACK", "56CAFFFE", '-' },
		{ "jmp (a0)", "4ED0", '-' },
		{ "jmp BACK(pc)", "4EFAFFFE", '-' },
		{ "jmp (BACK).w", "4EF80000", '-' },
		{ "jmp (BACK).l", "4EF900000000", '-' },
		{ "jmp $1234", "4EF81234", '-' },
		{ "jmp $12345", "4EF900012345", '-' },
		{ "jsr 4(a0)", "4EA80004", '-' },
		{ "jsr BACK(pc,d0.w)", "4EBB00FE", '-' },
		{ "lea BACK(pc),a0", "41FAFFFE", '-' },
		{ "lea (FWD,pc),a1", "43FA0004", '-' },
		{ "lea ($FF0000).l,a0", "41F900FF0000", '-' },
		{ "lea 4(a0),a0", "41E80004", '-' },
		{ "pea (a0)", "4850", '-' },
		{ "pea ($1234).w", "48781234", '-' },
		{ "chk d0,d1", "4380", '-' },
		{ "mulu.w #10,d0", "C0FC000A", '-' },
		{ "muls (a0),d1", "C3D0", '-' },
		{ "divu d1,d0", "80C1", '-' },
		{ "divs.w #3,d2", "85FC0003", '-' },
		{ "exg d0,d1", "C141", '-' },
		{ "exg a0,a1", "C149", '-' },
		{ "exg d0,a1", "C189", '-' },
		{ "exg a1,d0", "C189", '-' },
		{ "ext.w d0", "4880", '-' },
		{ "ext.l d1", "48C1", '-' },
		{ "swap d2", "4842", '-' },
		{ "link a6,#-8", "4E56FFF8", '-' },
		{ "unlk a6", "4E5E", '-' },
		{ "abcd d0,d1", "C300", '-' },
		{ "sbcd -(a0),-(a1)", "8308", '-' },
		{ "nop", "4E71", '-' },
		{ "rts", "4E75", '-' },
		{ "rte", "4E73", '-' },
		{ "rtr", "4E77", '-' },
		{ "reset", "4E70", '-' },
		{ "trapv", "4E76", '-' },
		{ "illegal", "4AFC", '-' },
		{ "stop #$2700", "4E722700", '-' },
		{ "trap #15", "4E4F", '-' },
		{ "move.b #-1,d0", "103C00FF", '-' },
		{ "move.w (a0,d0.w),d1", "32300000", '-' },
		{ "move.w (pc,d0.w),d1", "323B0000", '-' },
		{ "move.w 0(a0),d1", "32280000", '-' },
		{ "move.w 0(a0),d1", "3210", 'Z' },
		{ "add.w #1,d0", "06400001", '-' },
		{ "add.w #1,d0", "5240", 'Q' },
		{ "sub.l #8,a0", "5188", 'Q' },
		{ "move.l #1,d0", "7001", 'Q' },
		{ "move.l #$FFFFFFFF,d0", "70FF", 'Q' },
		{ "addi.w #1,d0", "06400001", 'Q' },
		{ "move.l #1,d0", "203C00000001", '-' },
		{ "lea.l 4(a0),a1", "43E80004", '-' },
		{ "pea.l (a0)", "4850", '-' },
		{ "bset.b #1,(a0)", "08D00001", '-' },
		{ "btst.l #1,d0", "08000001", '-' },
		{ "move.w d0,-2(a0)", "3140FFFE", '-' },
		{ "move.w d0,$FFFE(a0)", "3140FFFE", '-' },
	};

}

TEST_CASE("68000 instructions assemble to their documented encodings")
{
	for (const Encoding& encoding : c_Encodings)
	{
		AssemblerOptions options;
		options.OptimizeAddQuick = options.OptimizeSubQuick = options.OptimizeMoveQuick = encoding.Options == 'Q';
		options.OptimizeZeroDisplacement = encoding.Options == 'Z';
		std::string source = std::string("BACK:\n\t") + encoding.Source + "\n\tnop\nFWD:\n";
		CAPTURE(encoding.Source);
		CHECK(Bytes(source, options) == std::string(encoding.Expected) + "4E71");
	}
}

TEST_CASE("68000 mnemonics, registers and sizes are not case sensitive")
{
	CHECK(Bytes("\tMOVE.W\tD0,D1\n\tMove.L\t(A0)+,-(SP)\n\tBNE.S\t*\n") == "32002F1866FE");
}

TEST_CASE("68000 absolute addresses are short only when the value is already known and fits")
{
	// Defined earlier and inside the sign-extended word range: short.
	CHECK(Bytes("Port equ $FFFFC000\n\ttst.w Port\n") == "4A78C000");
	// Defined later: long, and it stays long in the final pass.
	CHECK(Bytes("\ttst.w Port\nPort equ $FFFFC000\n") == "4A79FFFFC000");
	// Does not fit a sign-extended word: long.
	CHECK(Bytes("Port equ $8000\n\ttst.w Port\n") == "4A7900008000");
	// An explicit size always wins.
	CHECK(Bytes("\ttst.w (Port).w\nPort equ $FFFFC000\n") == "4A78C000");
	CHECK(Bytes("Port equ $10\n\ttst.w (Port).l\n\ttst.w Port.l\n\ttst.w Port.w\n") == "4A79000000104A79000000104A780010");

	AssemblerOptions options;
	options.OptimizeAbsoluteShort = false;
	CHECK(Bytes("Port equ $10\n\ttst.w Port\n", options) == "4A7900000010");
	// "opt ow" switches the choice inside the source.
	CHECK(Bytes("Port equ $10\n\topt ow-\n\ttst.w Port\n\topt ow+\n\ttst.w Port\n") == "4A79000000104A780010");
}

TEST_CASE("68000 short absolute addressing rejects an address it cannot reach")
{
	AssemblyResult result = Assemble("\ttst.w ($12345).w\n");
	CHECK_FALSE(result.Success);
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Error, "cannot be reached with short absolute addressing", 1));
	// The 24-bit spelling of a RAM address is accepted.
	CHECK(Bytes("\ttst.w ($FFF000).w\n") == "4A78F000");
}

TEST_CASE("68000 unsized branches are short to earlier labels and word sized to later ones")
{
	CHECK(Bytes("Loop:\tnop\n\tbne Loop\n\tbeq Later\n\tnop\nLater:\trts\n") == "4E7166FC670000044E714E75");
	// A backward branch that is out of short range becomes a word branch.
	CHECK(Bytes("Loop:\tds.b 200\n\tbra Loop\n").substr(400) == "6000FF36");

	AssemblerOptions options;
	options.OptimizeBackwardBranches = false;
	CHECK(Bytes("Loop:\tnop\n\tbne Loop\n", options) == "4E716600FFFC");
}

TEST_CASE("68000 branch sizes stay stable when many forward references need several passes")
{
	// Every branch refers to a label defined later; the layout must be the same in every pass.
	std::string source;
	for (int index = 0; index < 15; index++)
		source += "\tbne L" + std::to_string(index) + "\n\tbne.s L" + std::to_string(index) + "\n";
	source += "\tnop\n";
	for (int index = 0; index < 15; index++)
		source += "L" + std::to_string(index) + ":\n";
	source += "\trts\n";
	AssemblyResult result = Assemble(source);
	REQUIRE(result.Success);
	REQUIRE(result.Binary.size() == 15 * 6 + 4);
	// First pair: bne.w from 0 and bne.s from 4, both to offset 92.
	CHECK(Hex({ result.Binary.begin(), result.Binary.begin() + 6 }) == "6600005A6656");
}

TEST_CASE("68000 branch range errors name the distance")
{
	AssemblyResult result = Assemble("\tbra.s Far\n\tds.b 200\nFar:\trts\n");
	CHECK_FALSE(result.Success);
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Error, "short branch out of range (200 bytes", 1));

	result = Assemble("\tbra.s Next\nNext:\trts\n");
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Error, "a short branch cannot target the next instruction", 1));

	result = Assemble("\tbra.w Far\n\torg $10000\nFar:\trts\n");
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Error, "branch out of range", 1));

	result = Assemble("\tbra.l Far\nFar:\trts\n");
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Error, "32-bit branches do not exist on the 68000", 1));
}

TEST_CASE("68000 invalid addressing modes and sizes are reported with the line")
{
	struct Case
	{
		const char* Source;
		const char* Message;
	};
	const Case cases[] =
	{
		{ "\tmove.w d0,#1\n", "addressing mode of '#1' is not allowed here" },
		{ "\tmove.b a0,d0\n", "addressing mode of 'a0' is not allowed here" },
		{ "\tlea d0,a0\n", "addressing mode of 'd0' is not allowed here" },
		{ "\tlea (a0)+,a1\n", "addressing mode of '(a0)+' is not allowed here" },
		{ "\tjmp d0\n", "addressing mode of 'd0' is not allowed here" },
		{ "\tclr.w a0\n", "addressing mode of 'a0' is not allowed here" },
		{ "\tclr.w 4(pc)\n", "is not allowed here" },
		{ "\tadd.w (a0),(a1)\n", "one operand must be a data register" },
		{ "\tmoveq #1,a0\n", "must be a data register" },
		{ "\tmoveq #300,d0\n", "does not fit in 8 bits" },
		{ "\tmove.b #$1FF,d0\n", "immediate value 511 does not fit in 8 bits" },
		{ "\taddq.w #9,d0\n", "quick value 9 is not in the range 1-8" },
		{ "\tasl.w #9,d0\n", "shift count 9 is not in the range 1-8" },
		{ "\tasl.l (a0)\n", "size .l is not valid" },
		{ "\tlea.w (a0),a1\n", "size .w is not valid" },
		{ "\tmovea.b d0,a0\n", "size .b is not valid" },
		{ "\ttrap #16\n", "vector 16 is not in the range 0-15" },
		{ "\tmove.w d0\n", "needs 2 operands, 1 given" },
		{ "\tmove.w d0,d1,d2\n", "too many operands" },
		{ "\tmovem.l d0,d1\n", "register list on one side" },
		{ "\tmove.w 4(d0),d1\n", "base register must be an address register or PC" },
		{ "\tmove.w 4(a0,sr),d1\n", "is not an index register" },
		{ "\tmove.w $12345(a0),d1\n", "displacement 74565 does not fit in 16 bits" },
		{ "\tmove.w 300(a0,d0.w),d1\n", "index displacement 300 does not fit in 8 bits" },
		{ "\tmove ccr,d0\n", "move from CCR does not exist on the 68000" },
		{ "\texg d0,(a0)\n", "exg needs two registers" },
		{ "\tfrobnicate d0\n", "unknown instruction, directive or macro 'frobnicate'" },
	};
	for (const Case& testCase : cases)
	{
		CAPTURE(testCase.Source);
		AssemblyResult result = Assemble(testCase.Source);
		CHECK_FALSE(result.Success);
		CHECK(HasDiagnostic(result, DiagnosticSeverity::Error, testCase.Message, 1));
		REQUIRE_FALSE(result.Diagnostics.empty());
		CHECK(result.Diagnostics[0].File == "test.asm");
	}
}

TEST_CASE("68000 out-of-range values that old sources rely on give a warning, not an error")
{
	AssemblyResult result = Assemble("\tmoveq #$FF,d0\n\tmove.w $FFFE(a0),d1\n\tbtst #9,(a0)\n");
	CHECK(result.Success);
	CHECK(Hex(result.Binary) == "70FF3228FFFE08100009");
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Warning, "sign-extended", 1));
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Warning, "negative value -2", 2));
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Warning, "taken modulo 8", 3));

	AssemblerOptions options;
	options.EnableWarnings = false;
	CHECK(Assemble("\tmoveq #$FF,d0\n", options).Diagnostics.empty());
}

TEST_CASE("68000 instructions at an odd address are an error unless automatic alignment is on")
{
	AssemblyResult result = Assemble("\tdc.b 1\n\tnop\n");
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Error, "instruction at an odd address", 2));

	result = Assemble("\tdc.b 1\n\tdc.w 2\n");
	CHECK(result.Success);
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Warning, "word or long data at an odd address", 2));

	AssemblerOptions options;
	options.AutoEven = true;
	result = Assemble("\tdc.b 1\nHere:\tnop\n\tdc.b 2\nData:\tdc.w 3\n", options);
	REQUIRE(result.Success);
	CHECK(Hex(result.Binary) == "01004E7102000003");
	// The labels name the aligned addresses.
	CHECK(Bytes("\tdc.b 1\nHere:\tnop\n\tdc.b 2\nData:\tdc.w 3\n\tdc.w Here,Data\n", options) == "01004E710200000300020006");
	CHECK(Bytes("\topt ae+\n\tdc.b 1\n\tnop\n") == "01004E71");
}

TEST_CASE("68000 register aliases: equr names a register and reg names a MOVEM list")
{
	CHECK(Bytes("counter equr d3\nptr equr a2\n\tmove.w (ptr)+,counter\n\tmove.w 4(ptr,counter.w),d0\n") == "361A30323004");
	CHECK(Bytes("saved reg d0-d2/a0\n\tmovem.l saved,-(sp)\n\tmovem.l (sp)+,saved\n") == "48E7E0804CDF0107");
	CHECK(Bytes("\tmovem.l d0-d7/a0-a6,-(sp)\n\tmovem.w (a0),sp\n\tmovem.l a6/d2,(a1)\n") == "48E7FFFE4C90800048D14004");

	AssemblyResult result = Assemble("counter equr d3\n\tmove.w #counter,d0\n");
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Error, "register name 'counter' cannot be used as a value", 2));
	result = Assemble("x equr q9\n");
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Error, "'q9' is not a register", 1));
}

TEST_CASE("68000 PC-relative operands take the target address and check the range")
{
	CHECK(Bytes("\tlea Table(pc),a0\n\tmove.w Table(pc,d0.w),d1\n\trts\nTable:\tdc.w 1\n") == "41FA0008323B00044E750001");
	// The displacement is counted from the extension word, wherever it is in the instruction.
	CHECK(Bytes("Table:\tdc.w 1\n\tbtst #1,Table(pc)\n\tmove.w Table(pc),4(a0)\n") == "0001083A0001FFFA317AFFF60004");

	AssemblyResult result = Assemble("\tlea Far(pc),a0\n\torg $9000\nFar:\trts\n");
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Error, "PC-relative target is out of range", 1));
	result = Assemble("\tmove.w Far(pc,d0.w),d1\n\tds.b 200\nFar:\trts\n");
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Error, "PC-relative indexed target is out of range", 1));
}

TEST_CASE("68000 quick-form and zero-displacement optimisations are off by default and follow opt")
{
	std::string source = "\topt oaq+,osq+,omq+,oz+\n\tadd.w #2,d0\n\tsub.w #2,d0\n\tmove.l #5,d1\n\tmove.w 0(a0),d2\n"
		"\topt oaq-,osq-,omq-,oz-\n\tadd.w #2,d0\n\tsub.w #2,d0\n\tmove.l #5,d1\n\tmove.w 0(a0),d2\n";
	CHECK(Bytes(source) == "544055407205341006400002044000022" "23C0000000534280000");
	// The explicit mnemonics are never rewritten.
	CHECK(Bytes("\topt oaq+,osq+\n\taddi.w #2,d0\n\tsubi.w #2,d0\n\tadda.w #2,a0\n") == "0640000204400002D0FC0002");
	// A value that is only known later cannot be optimised, in any pass.
	CHECK(Bytes("\topt oaq+\n\tadd.w #Two,d0\nTwo equ 2\n") == "06400002");
	// pusho / popo save and restore the switches.
	CHECK(Bytes("\tpusho\n\topt oaq+\n\tadd.w #1,d0\n\tpopo\n\tadd.w #1,d0\n") == "524006400001");
}
