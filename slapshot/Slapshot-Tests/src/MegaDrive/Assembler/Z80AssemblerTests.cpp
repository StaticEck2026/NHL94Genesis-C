#include <doctest/doctest.h>

#include "Slapshot/MegaDrive/Assembler/Z80Assembler.h"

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
		return Z80Assembler().AssembleSource(source, "test.z80", options);
	}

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

	bool HasError(const AssemblyResult& result, std::string_view text, uint32_t line)
	{
		for (const AssemblerDiagnostic& diagnostic : result.Diagnostics)
		{
			if (diagnostic.Severity == DiagnosticSeverity::Error && diagnostic.Message.find(text) != std::string::npos && diagnostic.Line == line)
				return true;
		}
		return false;
	}

	struct Encoding
	{
		const char* Source;
		const char* Expected;
	};

	// Written from the Zilog opcode tables. The undocumented forms and the ones z80asm 1.8 gets wrong
	// (IXH/IXL arithmetic, "and a,r", (ix) without a displacement) are here because the frozen z80asm
	// vectors cannot cover them.
	const Encoding c_Encodings[] =
	{
		{ "nop", "00" }, { "halt", "76" }, { "di", "F3" }, { "ei", "FB" }, { "exx", "D9" }, { "daa", "27" }, { "cpl", "2F" },
		{ "scf", "37" }, { "ccf", "3F" }, { "rlca", "07" }, { "rrca", "0F" }, { "rla", "17" }, { "rra", "1F" },
		{ "neg", "ED44" }, { "retn", "ED45" }, { "reti", "ED4D" }, { "rrd", "ED67" }, { "rld", "ED6F" },
		{ "ldi", "EDA0" }, { "ldir", "EDB0" }, { "ldd", "EDA8" }, { "lddr", "EDB8" }, { "cpi", "EDA1" }, { "cpir", "EDB1" },
		{ "ini", "EDA2" }, { "otir", "EDB3" }, { "outd", "EDAB" },
		{ "ld a,b", "78" }, { "ld b,(hl)", "46" }, { "ld (hl),e", "73" }, { "ld a,5", "3E05" }, { "ld (hl),$12", "3612" },
		{ "ld a,(bc)", "0A" }, { "ld a,(de)", "1A" }, { "ld (bc),a", "02" }, { "ld (de),a", "12" },
		{ "ld a,($1234)", "3A3412" }, { "ld ($1234),a", "323412" }, { "ld a,i", "ED57" }, { "ld a,r", "ED5F" },
		{ "ld i,a", "ED47" }, { "ld r,a", "ED4F" },
		{ "ld bc,$1234", "013412" }, { "ld de,1", "110100" }, { "ld hl,$ABCD", "21CDAB" }, { "ld sp,$0295", "319502" },
		{ "ld ix,$4000", "DD210040" }, { "ld iy,$4000", "FD210040" },
		{ "ld hl,($1234)", "2A3412" }, { "ld bc,($1234)", "ED4B3412" }, { "ld de,($1234)", "ED5B3412" }, { "ld sp,($1234)", "ED7B3412" },
		{ "ld ix,($1234)", "DD2A3412" }, { "ld ($1234),hl", "223412" }, { "ld ($1234),bc", "ED433412" }, { "ld ($1234),sp", "ED733412" },
		{ "ld ($1234),iy", "FD223412" }, { "ld sp,hl", "F9" }, { "ld sp,ix", "DDF9" },
		{ "ld a,(ix+5)", "DD7E05" }, { "ld (iy-3),b", "FD70FD" }, { "ld (ix+0),$2B", "DD36002B" }, { "ld h,(ix+1)", "DD6601" },
		{ "ld a,(ix)", "DD7E00" }, { "ld (iy),c", "FD7100" },
		{ "ld a,ixh", "DD7C" }, { "ld ixl,b", "DD68" }, { "ld iyh,iyl", "FD65" }, { "ld ixh,$12", "DD2612" },
		{ "push bc", "C5" }, { "push af", "F5" }, { "pop hl", "E1" }, { "push ix", "DDE5" }, { "pop iy", "FDE1" },
		{ "ex de,hl", "EB" }, { "ex af,af'", "08" }, { "ex (sp),hl", "E3" }, { "ex (sp),ix", "DDE3" },
		{ "add a,b", "80" }, { "add a,(hl)", "86" }, { "add a,5", "C605" }, { "adc a,c", "89" }, { "sub d", "92" }, { "sub 1", "D601" },
		{ "sbc a,e", "9B" }, { "and h", "A4" }, { "and a,b", "A0" }, { "xor a", "AF" }, { "xor a,(hl)", "AE" }, { "or l", "B5" },
		{ "or a,c", "B1" }, { "cp (hl)", "BE" }, { "cp a,b", "B8" }, { "cp $FF", "FEFF" }, { "adc a", "8F" }, { "sbc a", "9F" },
		{ "add a,(ix+2)", "DD8602" }, { "cp (iy-1)", "FDBEFF" }, { "and (ix)", "DDA600" },
		{ "add a,ixh", "DD84" }, { "add a,ixl", "DD85" }, { "sub iyh", "FD94" }, { "cp iyl", "FDBD" }, { "adc a,ixh", "DD8C" },
		{ "add hl,bc", "09" }, { "add hl,hl", "29" }, { "add hl,sp", "39" }, { "add ix,de", "DD19" }, { "add ix,ix", "DD29" },
		{ "add iy,sp", "FD39" }, { "adc hl,de", "ED5A" }, { "sbc hl,bc", "ED42" }, { "sbc hl,sp", "ED72" },
		{ "inc a", "3C" }, { "inc (hl)", "34" }, { "dec b", "05" }, { "inc hl", "23" }, { "dec sp", "3B" }, { "inc ix", "DD23" },
		{ "dec iy", "FD2B" }, { "inc (ix+4)", "DD3404" }, { "dec (ix)", "DD3500" }, { "inc ixh", "DD24" }, { "dec iyl", "FD2D" },
		{ "rlc b", "CB00" }, { "rrc (hl)", "CB0E" }, { "rl a", "CB17" }, { "rr c", "CB19" }, { "sla d", "CB22" }, { "sra e", "CB2B" },
		{ "srl h", "CB3C" }, { "sll a", "CB37" }, { "sl1 b", "CB30" }, { "rlc (ix+2)", "DDCB0206" }, { "srl (iy-2)", "FDCBFE3E" },
		{ "rl (ix)", "DDCB0016" }, { "rlc (ix+2),b", "DDCB0200" },
		{ "bit 7,a", "CB7F" }, { "bit 0,(hl)", "CB46" }, { "res 3,b", "CB98" }, { "set 6,(hl)", "CBF6" }, { "bit 7,(ix+0)", "DDCB007E" },
		{ "set 1,(iy+5)", "FDCB05CE" }, { "res 0,(ix)", "DDCB0086" }, { "set 2,(ix+1),c", "DDCB01D1" },
		{ "jp $1234", "C33412" }, { "jp nz,$1234", "C23412" }, { "jp c,$1234", "DA3412" }, { "jp m,$1234", "FA3412" }, { "jp (hl)", "E9" },
		{ "jp (ix)", "DDE9" }, { "jp (iy)", "FDE9" },
		{ "jr BACK", "18FE" }, { "jr FWD", "1801" }, { "jr nz,BACK", "20FE" }, { "jr c,FWD", "3801" }, { "djnz BACK", "10FE" },
		{ "call $1234", "CD3412" }, { "call z,$1234", "CC3412" }, { "call pe,$1234", "EC3412" },
		{ "ret", "C9" }, { "ret nz", "C0" }, { "ret c", "D8" }, { "ret po", "E0" }, { "ret p", "F0" },
		{ "rst 0", "C7" }, { "rst $38", "FF" }, { "rst 8", "CF" },
		{ "in a,($40)", "DB40" }, { "out ($7F),a", "D37F" }, { "in b,(c)", "ED40" }, { "in a,(c)", "ED78" }, { "out (c),e", "ED59" },
		{ "in (c)", "ED70" }, { "in f,(c)", "ED70" }, { "out (c),0", "ED71" },
		{ "im 0", "ED46" }, { "im 1", "ED56" }, { "im 2", "ED5E" },
	};

}

TEST_CASE("Z80 instructions assemble to their documented encodings")
{
	for (const Encoding& encoding : c_Encodings)
	{
		std::string source = std::string("BACK:\n\t") + encoding.Source + "\n\tnop\nFWD:\n";
		CAPTURE(encoding.Source);
		CHECK(Bytes(source) == std::string(encoding.Expected) + "00");
	}
}

TEST_CASE("Z80 invalid operand combinations are rejected")
{
	const Encoding cases[] =
	{
		{ "ld (hl),(hl)", "is not a valid combination" }, { "ld ixh,l", "is not a valid combination" },
		{ "ld ixh,iyl", "is not a valid combination" }, { "ld ixl,(ix+1)", "is not a valid combination" },
		{ "ld bc,de", "is not a valid combination" }, { "ld a,(sp)", "is not a valid combination" },
		{ "add hl,ix", "is not a valid combination" }, { "adc ix,bc", "is not a valid combination" },
		{ "and b,a", "the first operand must be A" }, { "push sp", "is not one of bc, de, hl, af, ix, iy" },
		{ "ex de,bc", "is not a valid combination" }, { "jr po,BACK", "is not one of the conditions nz, z, nc, c" },
		{ "jp q,BACK", "is not a condition" }, { "ret 5", "is not a condition" }, { "rlc ixh", "is not a valid operand" },
		{ "bit 8,a", "bit number 8 is not in the range 0-7" }, { "rst 5", "is not one of the addresses" },
		{ "im 3", "mode 3 is not 0, 1 or 2" }, { "ld a,300", "value 300 does not fit in 8 bits" },
		{ "ld (ix+200),a", "index displacement 200 is not in the range -128 to 127" },
		{ "ld hl,$12345", "does not fit in 16 bits" }, { "nop a", "needs 0 operands, 1 given" },
		{ "ld a", "needs 2 operands, 1 given" }, { "inc.w a", "take no size suffix" }, { "out (c),5", "is not an 8-bit register" },
	};
	for (const Encoding& testCase : cases)
	{
		CAPTURE(testCase.Source);
		AssemblyResult result = Assemble(std::string("BACK:\n\t") + testCase.Source + "\n");
		CHECK_FALSE(result.Success);
		CHECK(HasError(result, testCase.Expected, 2));
	}
}

TEST_CASE("Z80 relative jumps check their range")
{
	CHECK(Bytes("Top:\tds 126\n\tjr Top\n").substr(252) == "1880");
	AssemblyResult result = Assemble("Top:\tds 127\n\tjr Top\n");
	CHECK(HasError(result, "relative jump out of range (-129 bytes", 2));
	result = Assemble("\tdjnz Far\n\tds 128\nFar:\tret\n");
	CHECK(HasError(result, "relative jump out of range (128 bytes", 1));
}

TEST_CASE("Z80 data directives are little-endian and accept the Zilog and dotted spellings")
{
	CHECK(Bytes("\tdb 1,2,'AB',\"c\"\n\tdefb $FF\n\tdefm 'hi'\n\tdw $1234,1\n\tdefw $ABCD\n\tds 3\n\tdefs 2,$EE\n\tdc.w $1234\n\tdc.l $11223344\n")
		== "01024142" "63FF6869" "34120100" "CDAB" "000000" "EEEE" "3412" "44332211");
	CHECK(Bytes("\t.org $10\n\t.db 1\n\t.dw $1234\nStart:\t.equ 5\n") .substr(0, 6) == "013412");
}

TEST_CASE("Z80 number formats: $FF, 0FFh, 0xFF, %1010 and 1010b, with $ as the location counter")
{
	CHECK(Bytes("\tld a,$FF\n\tld a,0FFh\n\tld a,0xFF\n\tld a,%1010\n\tld a,1010b\n\tld a,17o\n") == "3EFF3EFF3EFF3E0A3E0A3E0F");
	CHECK(Bytes("\torg $100\nHere:\tjr $\n\tjp $+3\n\tdw $,Here\n") == "18FEC3050105010001");
}

TEST_CASE("Z80 labels may be written with or without a colon and instructions may start in column 1")
{
	CHECK(Bytes("PORT EQU $40\nstart:\n\tld a,PORT\nloop\n\tdec a\n\tjr nz,loop\nret\n") == "3E403D20FDC9");
	// SET is an instruction with two operands and a directive with a label and one value.
	CHECK(Bytes("Value set 1\nValue set Value+1\n\tset 3,a\n\tdb Value\n") == "CBDF02");
}

TEST_CASE("Z80 symbols can be made case insensitive, as asm80 treats them")
{
	AssemblerOptions options;
	options.CaseSensitiveSymbols = false;
	CHECK(Bytes("MainLoop:\n\tjp mainloop\n", options) == "C30000");
	AssemblyResult result = Assemble("MainLoop:\n\tjp mainloop\n");
	CHECK(HasError(result, "undefined symbol 'mainloop'", 2));
}

TEST_CASE("Z80 output can be trimmed with .binfrom and .binto")
{
	AssemblyResult result = Assemble("\t.binfrom 2\n\t.binto End-1\n\torg 0\n\tdb 1,2,3,4,5\nEnd:\n\tdb 6,7\n");
	REQUIRE(result.Success);
	CHECK(result.Origin == 2);
	CHECK(Hex(result.Binary) == "030405");
}

TEST_CASE("Z80 shares macros, repeats and conditionals with the 68000 assembler")
{
	std::string source =
		"ymwrite macro reg,value\n"
		"\tld (ix+0),\\reg\n"
		"\tld (ix+1),\\value\n"
		"\tendm\n"
		"FAST equ 1\n"
		"\tymwrite $2B,$80\n"
		"\tif FAST\n"
		"\trept 2\n"
		"\tnop\n"
		"\tendr\n"
		"\telse\n"
		"\thalt\n"
		"\tendif\n";
	CHECK(Bytes(source) == "DD36002BDD3601800000");
}
