#include <doctest/doctest.h>

#include "Slapshot/MegaDrive/Assembler/M68000Assembler.h"

#include <map>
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
		return M68000Assembler().AssembleSource(source, "main.asm", options);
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

	bool HasDiagnostic(const AssemblyResult& result, DiagnosticSeverity severity, std::string_view text, uint32_t line = 0, std::string_view file = {})
	{
		for (const AssemblerDiagnostic& diagnostic : result.Diagnostics)
		{
			if (diagnostic.Severity == severity && diagnostic.Message.find(text) != std::string::npos && (line == 0 || diagnostic.Line == line)
				&& (file.empty() || diagnostic.File == file))
				return true;
		}
		return false;
	}

	bool HasError(const AssemblyResult& result, std::string_view text, uint32_t line = 0, std::string_view file = {})
	{
		return HasDiagnostic(result, DiagnosticSeverity::Error, text, line, file);
	}

	int64_t SymbolValue(const AssemblyResult& result, std::string_view name)
	{
		for (const AssemblerSymbol& symbol : result.Symbols)
		{
			if (symbol.Name == name)
				return symbol.Value;
		}
		return -999999;
	}

	// In-memory file system for include and incbin.
	AssemblerOptions WithFiles(std::map<std::string, std::string> files)
	{
		AssemblerOptions options;
		options.ReadFile = [files = std::move(files)](const std::filesystem::path& path) -> std::optional<std::vector<uint8_t>>
		{
			auto iterator = files.find(path.generic_string());
			if (iterator == files.end())
				return std::nullopt;
			return std::vector<uint8_t>(iterator->second.begin(), iterator->second.end());
		};
		return options;
	}

}

// ---------------------------------------------------------------------------------------------------
// Expressions
// ---------------------------------------------------------------------------------------------------

TEST_CASE("Assembler numbers: decimal, $hex, %binary, @octal, 0x, h suffix and character constants")
{
	CHECK(Bytes("\tdc.w 4660,$1234,%1001000110100,@11064,0x1234,1234h\n") == "123412341234123412341234");
	CHECK(Bytes("\tdc.b 'A',\"B\",'A'+1\n\tdc.w 'AB'\n\tdc.l 'SEGA'\n") == "4142424142" "53454741");
	CHECK(Bytes("\tdc.b 'it''s',0\n\tdc.b 'a;b' ; comment\n") == "6974277300613B62");
	CHECK(HasError(Assemble("\tdc.l 'TOOLONG'\n"), "character constant is longer than 4 characters", 1));
	CHECK(HasError(Assemble("\tdc.w 12ab\n"), "invalid number '12ab'", 1));
	CHECK(HasError(Assemble("\tdc.b %\n"), "binary digits expected", 1));
}

TEST_CASE("Assembler expressions follow C precedence")
{
	CHECK(Bytes("\tdc.b 2+3*4,(2+3)*4,20/3,20%3,-5+10,1<<4|1,6&3^1,$F0>>4,~$F0&$FF,-(2+3)+10\n") == "0E1406020511030F" "0F05");
	CHECK(Bytes("\tdc.b 1+2<<1,7&3+1,1|2&0,10-2-3,2*3%4,+5,- 5 + 6\n") == "06040105020501");
	CHECK(Bytes("\tdc.l $FFFFFFFF+1-1,-1>>1&$FF,1<<31\n") == "FFFFFFFF000000FF80000000");
}

TEST_CASE("Assembler comparisons give -1 for true like asm68k and vasm, or 1 on request")
{
	std::string source = "\tdc.b 1=1,1==2,1<>2,1!=1,2>1,2<1,2>=2,1<=0,1&&2,0||0,!0,!5\n";
	CHECK(Bytes(source) == "FF00FF00FF00FF00FF00FF00");
	AssemblerOptions options;
	options.ComparisonTrueValue = 1;
	CHECK(Bytes(source, options) == "010001000100010001000100");
	// '!' between two values is asm68k's spelling of OR.
	CHECK(Bytes("\tdc.b 1!2\n") == "03");
}

TEST_CASE("Assembler location counter '*' is the address of the current statement")
{
	CHECK(Bytes("\torg $100\n\tdc.w *,*\nHere = *\n\tdc.w Here,*-Here\n\tbra.s *\n") == "010001000104000060FE");
}

TEST_CASE("Assembler expression errors are reported, not fatal")
{
	CHECK(HasError(Assemble("\tdc.b 1/0\n"), "division by zero", 1));
	CHECK(HasError(Assemble("\tdc.b (1+2\n"), "missing ')'", 1));
	CHECK(HasError(Assemble("\tdc.b 1+\n"), "is incomplete", 1));
	CHECK(HasError(Assemble("\tdc.b 1 2\n\tdc.b 3#4\n"), "unexpected '#'", 2));
	CHECK(HasError(Assemble("\tdc.l 99999999999999999999999\n"), "is too large", 1));
	CHECK(HasError(Assemble("\tdc.b " + std::string(5000, '(') + "1" + std::string(5000, ')') + "\n"), "nested too deeply", 1));
	CHECK(Bytes("\tdc.b def(Thing),strlen('hello')\nThing equ 1\n\tdc.b def(Thing)\n") == "0005FF");
}

// ---------------------------------------------------------------------------------------------------
// Labels and symbols
// ---------------------------------------------------------------------------------------------------

TEST_CASE("Assembler labels: column 1 with or without colon, indented with colon, and their values")
{
	AssemblyResult result = Assemble("\torg $200\nFirst\tnop\nSecond:\tnop\n  Third: nop\nFourth\n\tnop\n");
	REQUIRE(result.Success);
	CHECK(SymbolValue(result, "First") == 0x200);
	CHECK(SymbolValue(result, "Second") == 0x202);
	CHECK(SymbolValue(result, "Third") == 0x204);
	CHECK(SymbolValue(result, "Fourth") == 0x206);
	for (const AssemblerSymbol& symbol : result.Symbols)
		CHECK(symbol.IsLabel);
}

TEST_CASE("Assembler local labels (.name and @name) belong to the previous global label")
{
	std::string source =
		"First:\n"
		".loop\tnop\n"
		"\tbra.s .loop\n"
		"@done:\trts\n"
		"Second:\n"
		".loop\tnop\n"
		"\tbra.s .loop\n"
		"\tbra.s @done\n"
		"\tnop\n"
		"@done\trts\n";
	AssemblyResult result = Assemble(source);
	REQUIRE(result.Success);
	CHECK(Hex(result.Binary) == "4E7160FC4E754E7160FC60024E714E75");
	CHECK(SymbolValue(result, "First.loop") == 0);
	CHECK(SymbolValue(result, "Second.loop") == 6);
	CHECK(SymbolValue(result, "First@done") == 4);
	CHECK(SymbolValue(result, "Second@done") == 14);

	result = Assemble("First:\n\tbra.s .missing\nSecond:\n.missing\trts\n");
	CHECK(HasError(result, "undefined symbol 'First.missing'", 2));
}

TEST_CASE("Assembler reports duplicate and undefined symbols with their lines")
{
	AssemblyResult result = Assemble("Here:\tnop\nHere:\tnop\n\tjmp Nowhere\n");
	CHECK_FALSE(result.Success);
	CHECK(HasError(result, "symbol 'Here' is already defined", 2));
	CHECK(HasError(result, "undefined symbol 'Nowhere'", 3));

	CHECK(HasError(Assemble("A equ 1\nA equ 2\n"), "symbol 'A' is already defined", 2));
	// The same value again is harmless (headers included twice).
	CHECK(Assemble("A equ 1\nA equ 1\n").Success);
	CHECK(HasError(Assemble("9lives:\tnop\n"), "invalid symbol name '9lives'", 1));
	CHECK(HasError(Assemble("\tequ 5\n"), "equ needs a symbol name before it", 1));
}

TEST_CASE("Assembler equ is fixed while = and set can be reassigned and are used by position")
{
	CHECK(Bytes("V = 1\n\tdc.b V\nV = V+1\n\tdc.b V\nV set 9\n\tdc.b V\nK equ V*2\n\tdc.b K\n") == "01020912");
	AssemblyResult result = Assemble("K equ 5\nV = 1\nV = 2\n");
	REQUIRE(result.Success);
	CHECK(SymbolValue(result, "V") == 2);
	for (const AssemblerSymbol& symbol : result.Symbols)
		CHECK_FALSE(symbol.IsLabel);
}

TEST_CASE("Assembler symbol case sensitivity is an option; mnemonics never are")
{
	CHECK(HasError(Assemble("Start:\tnop\n\tjmp START\n"), "undefined symbol 'START'", 2));
	AssemblerOptions options;
	options.CaseSensitiveSymbols = false;
	CHECK(Bytes("Start:\tnop\n\tJMP START\nvalue EQU 3\n\tdc.b VALUE\n", options) == "4E714EF8000003");
	CHECK(HasError(Assemble("Start:\tnop\nSTART:\tnop\n", options), "is already defined", 2));
}

TEST_CASE("Assembler predefined symbols come from the options")
{
	AssemblerOptions options;
	options.Defines = { { "CHECKSUM", 1 }, { "REV", 0x12 } };
	CHECK(Bytes("\tif CHECKSUM\n\tdc.b REV\n\tendif\n", options) == "12");
	options.Defines = { { "bad name", 1 } };
	CHECK(HasError(Assemble("\tnop\n", options), "invalid symbol name 'bad name'"));
}

TEST_CASE("Assembler forward references resolve in a later pass")
{
	CHECK(Bytes("\tdc.w Later,Size\n\tdc.l Later+Size\nLater:\tdc.b 1,2,3\nSize equ *-Later\n") == "00080003" "0000000B" "010203");
	// A size that depends on a later symbol needs an extra pass and still settles.
	AssemblyResult result = Assemble("\tds.b Count\nAfter:\tdc.b 1\nCount equ 4\n");
	REQUIRE(result.Success);
	CHECK(SymbolValue(result, "After") == 4);
	CHECK(Hex(result.Binary) == "0000000001");
}

TEST_CASE("Assembler reports source whose symbol values never settle")
{
	// Each pass makes the block one byte longer than the pass before.
	AssemblyResult result = Assemble("Start:\tds.b End-Start+1\nEnd:\n");
	CHECK_FALSE(result.Success);
	CHECK(HasError(result, "did not settle"));
}

// ---------------------------------------------------------------------------------------------------
// Data and layout directives
// ---------------------------------------------------------------------------------------------------

TEST_CASE("Assembler dc, dcb and ds emit bytes, words and longs")
{
	CHECK(Bytes("\tdc.b 1,-1,255\n\tdc.b 0\n\tdc.w 1,-2,$FFFF\n\tdc.l 1,-1\n\tdc 7\n") == "01FFFF00" "0001FFFEFFFF" "00000001FFFFFFFF" "0007");
	CHECK(Bytes("\tdcb.b 3,$AA\n\tdcb.w 2,$1234\n\tdcb.l 1,5\n\tdcb.b 2\n") == "AAAAAA" "12341234" "00000005" "0000");
	CHECK(Bytes("\tdc.b 1\n\tds.b 2\n\tds.w 1\n\tds.l 1\n\tds 1\n\tdc.b 2\n") == "01" "0000" "0000" "00000000" "0000" "02");
	CHECK(HasError(Assemble("\tdc.b 256\n"), "value 256 does not fit in 1 byte", 1));
	CHECK(HasError(Assemble("\tdc.b -129\n"), "does not fit in 1 byte", 1));
	CHECK(HasError(Assemble("\tdc.w $10000\n"), "value 65536 does not fit in 2 bytes", 1));
	CHECK(HasError(Assemble("\tdc.l $100000000\n"), "does not fit in 4 bytes", 1));
	CHECK(HasError(Assemble("\tdc.b\n"), "dc.b needs at least one value", 1));
	CHECK(HasError(Assemble("\tdc.b 1,,2\n"), "a value is missing between commas", 1));
}

TEST_CASE("Assembler even, odd, align and cnop pad with zeros")
{
	CHECK(Bytes("\tdc.b 1\n\teven\n\tdc.b 2\n\teven\n\teven\n\tdc.b 3\n\todd\n\todd\n\tdc.b 4\n") == "010002000304");
	CHECK(Bytes("\tdc.b 1\n\talign 4\n\tdc.b 2\n\talign 4\n\tdc.b 3\n\tcnop 2,4\n\tdc.b 4\n") == "01000000020000000300" "04");
	// A label on the directive names the aligned address.
	AssemblyResult result = Assemble("\tdc.b 1\nAligned:\teven\n\tdc.b 2\n");
	CHECK(SymbolValue(result, "Aligned") == 2);
	CHECK(HasError(Assemble("\talign 0\n"), "alignment 0 is out of range", 1));
	CHECK(HasError(Assemble("\tcnop 4,4\n"), "cnop 4,4 is out of range", 1));

	AssemblerOptions options;
	options.AlignIsPowerOfTwo = true;
	CHECK(Bytes("\tdc.b 1\n\talign 2\n\tdc.b 2\n", options) == "0100000002");
}

TEST_CASE("Assembler rs, rsset and rsreset lay out structures without emitting bytes")
{
	std::string source =
		"\trsreset\n"
		"obj_x\trs.w 1\n"
		"obj_y\trs.w 1\n"
		"obj_ptr\trs.l 2\n"
		"obj_flag\trs.b 3\n"
		"obj_size\trs.b 0\n"
		"\trsset $FF0000\n"
		"ram_a\trs.b 1\n"
		"ram_b\trs 1\n"
		"ram_end = __rs\n";
	AssemblyResult result = Assemble(source);
	REQUIRE(result.Success);
	CHECK(result.Binary.empty());
	CHECK(SymbolValue(result, "obj_x") == 0);
	CHECK(SymbolValue(result, "obj_y") == 2);
	CHECK(SymbolValue(result, "obj_ptr") == 4);
	CHECK(SymbolValue(result, "obj_flag") == 12);
	CHECK(SymbolValue(result, "obj_size") == 15);
	CHECK(SymbolValue(result, "ram_a") == 0xFF0000);
	CHECK(SymbolValue(result, "ram_b") == 0xFF0001);
	CHECK(SymbolValue(result, "ram_end") == 0xFF0003);
}

TEST_CASE("Assembler org sets the origin, fills gaps and allows going back to patch earlier bytes")
{
	AssemblyResult result = Assemble("\torg $1000\nStart:\tdc.b 1,2\n\torg $1006\n\tdc.b 3\n");
	REQUIRE(result.Success);
	CHECK(result.Origin == 0x1000);
	CHECK(Hex(result.Binary) == "01020000000003");

	AssemblerOptions options;
	options.FillByte = 0xFF;
	CHECK(Hex(Assemble("\tdc.b 1\n\torg 4\n\tdc.b 2\n", options).Binary) == "01FFFFFF02");

	// A lower org after a higher one extends the image downwards.
	result = Assemble("\torg $20\n\tdc.b 2\n\torg $1E\n\tdc.b 1\n");
	CHECK(result.Origin == 0x1E);
	CHECK(Hex(result.Binary) == "010002");

	// SNASM68K sources reserve a length word and come back to fill it in.
	std::string source =
		"Text:\n"
		"@begin\t=\t*\n"
		"\tdc.w\t0\n"
		"\tdc.b\t'Hello'\n"
		"\tif *&1\n"
		"\tdc.b\t0\n"
		"\tendif\n"
		"@end\t=\t*\n"
		"\torg\t@begin\n"
		"\tdc.w\t@end-@begin\n"
		"\torg\t@end\n"
		"\tdc.b\t$EE\n";
	CHECK(Bytes(source) == "000848656C6C6F00EE");
	CHECK(HasError(Assemble("\torg -1\n"), "outside the 32-bit address space", 1));
	CHECK(HasError(Assemble("\torg\n"), "org needs an address", 1));
}

TEST_CASE("Assembler obj and objend assemble code for a different run address")
{
	std::string source =
		"\torg $100\n"
		"RomCopy:\n"
		"\tobj $FFFF8000\n"
		"RamCode:\tnop\n"
		".loop\tbra.s .loop\n"
		"\tjmp (RamCode).w\n"
		"\tdc.l *\n"
		"\tobjend\n"
		"RomEnd:\tdc.w RomEnd-RomCopy\n";
	AssemblyResult result = Assemble(source);
	REQUIRE(result.Success);
	CHECK(result.Origin == 0x100);
	CHECK(Hex(result.Binary) == "4E7160FE4EF88000FFFF8008000C");
	CHECK(SymbolValue(result, "RamCode") == 0xFFFF8000ll);
	CHECK(SymbolValue(result, "RomCopy") == 0x100);
	CHECK(SymbolValue(result, "RomEnd") == 0x10C);
	// The source map uses the run-time address.
	REQUIRE(result.SourceMap.size() >= 2);
	CHECK(result.SourceMap[0].Address == 0xFFFF8000u);
	CHECK(result.SourceMap[0].Line == 4);
	CHECK(result.SourceMap[0].Length == 2);
}

TEST_CASE("Assembler comments: ';' anywhere, '*' in column 1, and text after the operands")
{
	CHECK(Bytes("* a comment line\n; another\n\tmoveq #1,d0\t; trailing\n\tmoveq #2,d1    old style comment\n\tnop  comment\n\tdc.b 1, 2 ,3\n") == "700172024E71010203");
	CHECK(Bytes("\tdc.b 1 + 2, 4 -1 text after\n") == "0303");
}

TEST_CASE("Assembler end stops the assembly and ignores the rest of the file")
{
	CHECK(Bytes("\tnop\n\tend\n\tthis is not assembly\n") == "4E71");
}

TEST_CASE("Assembler accepts listing and section directives without effect")
{
	CHECK(Bytes("\tlist\n\tnolist\n\tpage\n\ttitle 'x'\n\tsection code\n\tpushs\n\tpops\n\topt l.,ws+,d-\n\txdef Foo\nFoo:\tnop\n") == "4E71");
}

// ---------------------------------------------------------------------------------------------------
// Includes
// ---------------------------------------------------------------------------------------------------

TEST_CASE("Assembler include reads files through the hook, relative to the including file")
{
	AssemblerOptions options = WithFiles({
		{ "src/defs.inc", "VALUE equ $42\n\tinclude \"sub/more.inc\"\n" },
		{ "src/sub/more.inc", "OTHER equ $43\n\tinclude ..\\last.inc\n" },
		{ "src/last.inc", "LAST equ $44\n" },
		{ "lib/shared.inc", "SHARED equ $45\n" },
	});
	options.IncludeDirectories = { "lib" };
	std::string source = "\tinclude 'defs.inc'\t; quoted\n\tinclude shared.inc\n\tdc.b VALUE,OTHER,LAST,SHARED\n";
	AssemblyResult result = M68000Assembler().AssembleSource(source, "src/main.asm", options);
	REQUIRE(result.Success);
	CHECK(Hex(result.Binary) == "42434445");
	REQUIRE(result.SourceMap.size() == 1);
	CHECK(result.SourceMap[0].File == "src/main.asm");
	CHECK(result.SourceMap[0].Line == 3);
}

TEST_CASE("Assembler diagnostics inside an include carry that file's name and line")
{
	AssemblerOptions options = WithFiles({ { "code.asm", "\tnop\n\tmove.w d0,#1\n" } });
	AssemblyResult result = Assemble("\tinclude code.asm\n\tbogus\n", options);
	CHECK(HasError(result, "is not allowed here", 2, "code.asm"));
	CHECK(HasError(result, "unknown instruction", 2, "main.asm"));

	result = Assemble("\tnop\n\tinclude missing.asm\n", options);
	CHECK(HasError(result, "include file 'missing.asm' not found", 2, "main.asm"));
	CHECK(HasError(Assemble("\tinclude\n", options), "include needs a file name", 1));
}

TEST_CASE("Assembler stops a file that includes itself")
{
	AssemblerOptions options = WithFiles({ { "loop.asm", "\tinclude loop.asm\n" } });
	AssemblyResult result = Assemble("\tinclude loop.asm\n", options);
	CHECK_FALSE(result.Success);
	CHECK(HasError(result, "includes are nested more than 32 deep"));
}

TEST_CASE("Assembler incbin inserts a file, optionally a part of it")
{
	AssemblerOptions options = WithFiles({ { "data/blob.bin", std::string("\x01\x02\x03\x04\x05\x00\xFF", 7) } });
	CHECK(Bytes("\tincbin data\\blob.bin\n", options) == "010203040500FF");
	CHECK(Bytes("\tincbin \"data/blob.bin\",2\n", options) == "03040500FF");
	CHECK(Bytes("\tbinclude 'data/blob.bin',1,3\t; part\n", options) == "020304");
	CHECK(Bytes("Blob:\tincbin data/blob.bin,5,0\nEnd:\tdc.b End-Blob\n", options) == "00");
	CHECK(HasError(Assemble("\tincbin data/blob.bin,4,9\n", options), "are outside 'data/blob.bin' (7 bytes)", 1));
	CHECK(HasError(Assemble("\tincbin nope.bin\n", options), "binary file 'nope.bin' not found", 1));
}

// ---------------------------------------------------------------------------------------------------
// Macros
// ---------------------------------------------------------------------------------------------------

TEST_CASE("Assembler macros substitute positional parameters, the size suffix and narg")
{
	std::string source =
		"load\tmacro\n"
		"\tmove.\\0\t#\\1,\\2\n"
		"\tdc.b\tnarg,\\#\n"
		"\tendm\n"
		"\tload.w\t$1234,d0\n"
		"\tLOAD.l\t1,d1\n";
	CHECK(Bytes(source) == "303C12340202" "223C000000010202");
}

TEST_CASE("Assembler macros accept named parameters and more than nine arguments")
{
	std::string source =
		"vdp\tmacro reg,value\n"
		"\tmove.w\t#$8000+(\\reg<<8)+\\value,d0\n"
		"\tendm\n"
		"bytes\tmacro\n"
		"\tdc.b\t\\1,\\9,\\10,\\12\n"
		"\tendm\n"
		"\tvdp\t15,2\n"
		"\tbytes\t1,2,3,4,5,6,7,8,9,10,11,12\n";
	CHECK(Bytes(source) == "303C8F02" "01090A0C");
	// The vasm spelling "macro name" works too.
	CHECK(Bytes("\tmacro twice\n\tdc.b \\1,\\1\n\tendm\n\ttwice 7\n") == "0707");
}

TEST_CASE("Assembler macro arguments keep strings, parentheses and <bracketed> text together")
{
	std::string source =
		"str\tmacro\n"
		"\tdc.b\t\\1\n"
		"\tdc.b\t\\2\n"
		"\tendm\n"
		"op\tmacro\n"
		"\t\\1\n"
		"\tendm\n"
		"\tstr\t'a,b',<1,2,3>\n"
		"\top\t<move.w 2(a0,d0.w),d1>\n"
		"\tstr\t(1+2)*3,-1\n";
	CHECK(Bytes(source) == "612C62010203" "32300002" "09FF");
}

TEST_CASE("Assembler \\@ gives every macro invocation its own labels")
{
	std::string source =
		"wait\tmacro\n"
		"loop\\@\tdbf\td0,loop\\@\n"
		"\tendm\n"
		"\twait\n"
		"\twait\n";
	AssemblyResult result = Assemble(source);
	REQUIRE(result.Success);
	CHECK(Hex(result.Binary) == "51C8FFFE51C8FFFE");
	CHECK(SymbolValue(result, "loop_1") == 0);
	CHECK(SymbolValue(result, "loop_2") == 4);
}

TEST_CASE("Assembler shift and mexit work, including inside a repeat in the macro body")
{
	std::string source =
		"list\tmacro\n"
		"\trept\tnarg\n"
		"\tdc.b\t\\1\n"
		"\tshift\n"
		"\tendr\n"
		"\tendm\n"
		"upto3\tmacro\n"
		"\tdc.b\t\\1\n"
		"\tif\t\\1>=3\n"
		"\tmexit\n"
		"\tendif\n"
		"\tupto3\t\\1+1\n"
		"\tendm\n"
		"\tlist\t1,2,3,4\n"
		"\tupto3\t1\n"
		"\tdc.b\t$EE\n";
	CHECK(Bytes(source) == "01020304" "010203" "EE");
	CHECK(HasError(Assemble("\tmexit\n"), "MEXIT outside a macro", 1));
	CHECK(HasError(Assemble("\tshift\n"), "SHIFT outside a macro", 1));
}

TEST_CASE("Assembler macros can invoke other macros and carry a label")
{
	std::string source =
		"inner\tmacro\n"
		"\tdc.b\t\\1\n"
		"\tendm\n"
		"outer\tmacro\n"
		"\tinner\t\\1\n"
		"\tinner\t\\2\n"
		"\tendm\n"
		"Here:\touter\t5,6\n"
		"\tdc.b\tHere\n";
	CHECK(Bytes(source) == "050600");
}

TEST_CASE("Assembler errors inside a macro name the macro and where it was invoked")
{
	std::string source =
		"bad\tmacro\n"
		"\tmove.w\t\\1,#0\n"
		"\tendm\n"
		"\tnop\n"
		"\tbad\td0\n";
	AssemblyResult result = Assemble(source);
	CHECK(HasError(result, "is not allowed here (in macro 'bad' invoked at main.asm:5)", 2));
}

TEST_CASE("Assembler reports unterminated and stray block directives")
{
	CHECK(HasError(Assemble("m\tmacro\n\tnop\n"), "macro 'm' has no ENDM", 1));
	CHECK(HasError(Assemble("\tendm\n"), "ENDM without MACRO", 1));
	CHECK(HasError(Assemble("\trept 2\n\tnop\n"), "REPT without ENDR", 1));
	CHECK(HasError(Assemble("\tendr\n"), "ENDR without REPT", 1));
	CHECK(HasError(Assemble("\twhile 1\n\tnop\n"), "WHILE without ENDW", 1));
	CHECK(HasError(Assemble("\tendw\n"), "ENDW without WHILE", 1));
	CHECK(HasError(Assemble("\tmacro\n\tendm\n"), "macro needs a name", 1));
}

TEST_CASE("Assembler rept and while repeat blocks, and nest")
{
	CHECK(Bytes("\trept 3\n\tdc.b 1\n\trept 2\n\tdc.b 2\n\tendr\n\tendr\n\trept 0\n\tdc.b 9\n\tendr\n") == "010202010202010202");
	CHECK(Bytes("N = 0\n\twhile N<4\n\tdc.b N\nN = N+1\n\tendw\n\twhile 0\n\tdc.b 9\n\tendw\n") == "00010203");
}

// ---------------------------------------------------------------------------------------------------
// Conditionals
// ---------------------------------------------------------------------------------------------------

TEST_CASE("Assembler conditionals: if, else, elseif, endif and endc")
{
	std::string source =
		"V equ 2\n"
		"\tif V=1\n\tdc.b 1\n\telseif V=2\n\tdc.b 2\n\telseif V=2\n\tdc.b 22\n\telse\n\tdc.b 3\n\tendif\n"
		"\tif V=9\n\tdc.b 4\n\telse\n\tdc.b 5\n\tendc\n"
		"\tIF V\n\tdc.b 6\n\tENDIF\n";
	CHECK(Bytes(source) == "020506");
}

TEST_CASE("Assembler conditionals: ifeq, ifne, ifgt, ifge, iflt, ifle, ifd, ifnd, ifc, ifnc")
{
	std::string source =
		"Z equ 0\nP equ 5\nN equ -5\n"
		"\tifeq Z\n\tdc.b 1\n\tendc\n\tifeq P\n\tdc.b $F1\n\tendc\n"
		"\tifne P\n\tdc.b 2\n\tendc\n\tifne Z\n\tdc.b $F2\n\tendc\n"
		"\tifgt P\n\tdc.b 3\n\tendc\n\tifgt Z\n\tdc.b $F3\n\tendc\n"
		"\tifge Z\n\tdc.b 4\n\tendc\n\tifge N\n\tdc.b $F4\n\tendc\n"
		"\tiflt N\n\tdc.b 5\n\tendc\n\tiflt Z\n\tdc.b $F5\n\tendc\n"
		"\tifle Z\n\tdc.b 6\n\tendc\n\tifle P\n\tdc.b $F6\n\tendc\n"
		"\tifd P\n\tdc.b 7\n\tendc\n\tifd Q\n\tdc.b $F7\n\tendc\n"
		"\tifnd Q\n\tdc.b 8\n\tendc\n\tifnd P\n\tdc.b $F8\n\tendc\n"
		"\tifc 'abc','abc'\n\tdc.b 9\n\tendc\n\tifc 'abc','abd'\n\tdc.b $F9\n\tendc\n"
		"\tifnc abc,abd\n\tdc.b 10\n\tendc\n\tifnc abc,abc\n\tdc.b $FA\n\tendc\n";
	CHECK(Bytes(source) == "0102030405060708090A");
}

TEST_CASE("Assembler skipped conditional blocks are not assembled and nest correctly")
{
	std::string source =
		"\tif 0\n"
		"\tthis is not assembly\n"
		"\tif 1\n\tdc.b 1\n\telse\n\tdc.b 2\n\tendif\n"
		"\tinclude nothing.asm\n"
		"\tif Undefined+1/0\n\tendif\n"
		"\telse\n"
		"\tdc.b 3\n"
		"\tendif\n";
	CHECK(Bytes(source) == "03");
	// A macro argument can choose the branch.
	CHECK(Bytes("pick\tmacro\n\tif \\1=1\n\tdc.b $11\n\telseif \\1=2\n\tdc.b $22\n\telse\n\tdc.b $33\n\tendif\n\tendm\n\tpick 1\n\tpick 2\n\tpick 3\n") == "112233");
}

TEST_CASE("Assembler reports unbalanced conditionals")
{
	CHECK(HasError(Assemble("\tnop\n\tif 1\n\tnop\n"), "IF without ENDIF", 2));
	CHECK(HasError(Assemble("\tendif\n"), "ENDIF without IF", 1));
	CHECK(HasError(Assemble("\telse\n"), "ELSE without IF", 1));
	CHECK(HasError(Assemble("\tif 1\n\telse\n\telse\n\tendif\n"), "ELSE after ELSE", 3));
	CHECK(HasError(Assemble("\tif\n\tendif\n"), "if needs a condition", 1));
}

// ---------------------------------------------------------------------------------------------------
// Messages
// ---------------------------------------------------------------------------------------------------

TEST_CASE("Assembler inform maps its severity to notes, warnings and errors")
{
	AssemblyResult result = Assemble("V equ 255\n\tinform 0,\"value %d is $%h in %s\",V,V,'hex'\n\tinform 1,'careful'\n\tnop\n");
	CHECK(result.Success);
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Note, "value 255 is $FF in hex", 2));
	CHECK(HasDiagnostic(result, DiagnosticSeverity::Warning, "careful", 3));

	result = Assemble("\tinform 2,'broken'\n\tnop\n");
	CHECK_FALSE(result.Success);
	CHECK(HasError(result, "broken", 1));
	CHECK(Hex(result.Binary) == "4E71");

	// Severity 3 stops the assembly.
	result = Assemble("\tinform 3,'fatal'\n\tbogus line\n");
	CHECK(HasError(result, "fatal", 1));
	CHECK(result.Diagnostics.size() == 1);

	CHECK(HasError(Assemble("\tfail 'stop here'\n"), "stop here", 1));
	CHECK(HasDiagnostic(Assemble("\tprintt 'hello'\n"), DiagnosticSeverity::Note, "hello", 1));
	CHECK(HasDiagnostic(Assemble("\tprintv 16\n"), DiagnosticSeverity::Note, "16 ($10)", 1));
}

// ---------------------------------------------------------------------------------------------------
// Results
// ---------------------------------------------------------------------------------------------------

TEST_CASE("Assembler result lists symbols by value and maps addresses to source lines")
{
	AssemblyResult result = Assemble("\torg $400\nB_Label:\tmoveq #0,d0\nC equ 2\nA_Label:\n\tdc.b 1,2\n\tdc.b 3,4\n\trts\n");
	REQUIRE(result.Success);
	REQUIRE(result.Symbols.size() == 3);
	CHECK(result.Symbols[0].Name == "C");
	CHECK_FALSE(result.Symbols[0].IsLabel);
	CHECK(result.Symbols[1].Name == "B_Label");
	CHECK(result.Symbols[1].IsLabel);
	CHECK(result.Symbols[2].Name == "A_Label");
	CHECK(result.Symbols[2].Value == 0x402);

	REQUIRE(result.SourceMap.size() == 4);
	CHECK(result.SourceMap[0].Address == 0x400);
	CHECK(result.SourceMap[0].Length == 2);
	CHECK(result.SourceMap[0].Line == 2);
	CHECK(result.SourceMap[0].File == "main.asm");
	CHECK(result.SourceMap[1].Address == 0x402);
	CHECK(result.SourceMap[1].Length == 2);
	CHECK(result.SourceMap[1].Line == 5);
	CHECK(result.SourceMap[2].Line == 6);
	CHECK(result.SourceMap[2].Address == 0x404);
	CHECK(result.SourceMap[3].Address == 0x406);
	CHECK(result.SourceMap[3].Line == 7);
}

TEST_CASE("Assembler handles CR LF and bare CR line endings and a missing final newline")
{
	CHECK(Bytes("\tnop\r\n\trts\r\n") == "4E714E75");
	CHECK(Bytes("\tnop\r\trts") == "4E714E75");
	AssemblyResult result = Assemble("\tnop\r\n\tbogus\r\n");
	CHECK(HasError(result, "unknown instruction", 2));
}

TEST_CASE("Assembler reports a missing source file instead of throwing")
{
	AssemblerOptions options = WithFiles({});
	AssemblyResult result = M68000Assembler().AssembleFile("does/not/exist.asm", options);
	CHECK_FALSE(result.Success);
	REQUIRE(result.Diagnostics.size() == 1);
	CHECK(result.Diagnostics[0].Message.find("cannot read source file") != std::string::npos);

	result = M68000Assembler().AssembleFile("/definitely/not/a/real/path/file.asm");
	CHECK_FALSE(result.Success);
}

// ---------------------------------------------------------------------------------------------------
// Limits
// ---------------------------------------------------------------------------------------------------

TEST_CASE("Assembler limits: a macro that invokes itself forever is stopped")
{
	AssemblyResult result = Assemble("forever\tmacro\n\tforever\n\tendm\n\tforever\n");
	CHECK_FALSE(result.Success);
	CHECK(HasError(result, "macro 'forever' is nested more than 64 deep"));
}

TEST_CASE("Assembler limits: a macro whose arguments double every level cannot exhaust memory")
{
	AssemblyResult result = Assemble("grow\tmacro\n\tgrow\t\\1\\1\\1\\1\\1\\1\\1\\1\n\tendm\n\tgrow\tAAAAAAAAAAAAAAAA\n");
	CHECK_FALSE(result.Success);
	CHECK(HasError(result, "a line grew beyond 32768 characters"));
}

TEST_CASE("Assembler limits: endless while loops and oversized repeats stop with a diagnostic")
{
	AssemblerOptions options;
	options.MaxStatements = 20000;
	AssemblyResult result = Assemble("\twhile 1\n\tnop\n\tendw\n", options);
	CHECK_FALSE(result.Success);
	CHECK(HasError(result, "an endless macro, repeat or while loop is likely"));

	result = Assemble("\trept $7FFFFFFF\n\tnop\n\tendr\n");
	CHECK(HasError(result, "repeat count 2147483647 is larger than the maximum", 1));

	result = Assemble("\trept 1000\n\trept 1000\n\trept 1000\n\tnop\n\tendr\n\tendr\n\tendr\n", options);
	CHECK(HasError(result, "an endless macro, repeat or while loop is likely"));
}

TEST_CASE("Assembler limits: output larger than MaxOutputSize is refused")
{
	CHECK(HasError(Assemble("\tds.b $7FFFFFFFFFFF\n"), "larger than the maximum output size", 1));
	CHECK(HasError(Assemble("\tdcb.l $40000000,1\n"), "larger than the maximum output size", 1));
	CHECK(HasError(Assemble("\tdc.b 1\n\torg $F000000\n\tdc.b 2\n"), "the output spans more than the maximum", 3));

	AssemblerOptions options;
	options.MaxOutputSize = 16;
	AssemblyResult result = Assemble("\trept 100\n\tdc.l 1\n\tendr\n", options);
	CHECK_FALSE(result.Success);
	CHECK(HasError(result, "the output spans more than the maximum of 16 bytes"));
	CHECK(result.Binary.size() <= 16);
}

TEST_CASE("Assembler limits: assembly stops after MaxErrors errors")
{
	std::string source;
	for (int index = 0; index < 500; index++)
		source += "\tbogus\n";
	AssemblyResult result = Assemble(source);
	CHECK_FALSE(result.Success);
	CHECK(result.Diagnostics.size() == 101);
	CHECK(HasError(result, "100 errors; assembly stopped"));
}
