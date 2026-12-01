#include <doctest/doctest.h>

#include "Slapshot/MegaDrive/Assembler/M68000Assembler.h"
#include "Slapshot/MegaDrive/Assembler/Z80Assembler.h"

#include <map>
#include <random>
#include <string>
#include <string_view>
#include <vector>

using namespace Slapshot::MegaDrive;

namespace {

	uint32_t Read16(const std::vector<uint8_t>& bytes, size_t offset)
	{
		return (static_cast<uint32_t>(bytes[offset]) << 8) | bytes[offset + 1];
	}

	uint32_t Read32(const std::vector<uint8_t>& bytes, size_t offset)
	{
		return (Read16(bytes, offset) << 16) | Read16(bytes, offset + 2);
	}

	int64_t SymbolValue(const AssemblyResult& result, std::string_view name)
	{
		for (const AssemblerSymbol& symbol : result.Symbols)
		{
			if (symbol.Name == name)
				return symbol.Value;
		}
		return -1;
	}

	std::string FirstError(const AssemblyResult& result)
	{
		for (const AssemblerDiagnostic& diagnostic : result.Diagnostics)
		{
			if (diagnostic.Severity == DiagnosticSeverity::Error)
				return diagnostic.File + ":" + std::to_string(diagnostic.Line) + ": " + diagnostic.Message;
		}
		return {};
	}

	// A Z80 sound driver stub in the style Mega Drive projects use: waits on the YM2612 busy flag, writes
	// a register, then idles.
	const char* c_Z80Driver =
		"; Z80 driver\n"
		"YM_ADDR\tEQU $4000\n"
		"YM_DAC_ENABLE\tEQU $2B\n"
		"\torg $0000\n"
		"Z80_Start:\n"
		"\tdi\n"
		"\tld sp,Z80_StackTop\n"
		"\tim 1\n"
		"\tld ix,YM_ADDR\n"
		"\tjr Init\n"
		"\tds $38-$\n"
		"Vblank:\t\t\t\t; rst $38\n"
		"\tpush af\n"
		"\tld a,(Tick)\n"
		"\tinc a\n"
		"\tld (Tick),a\n"
		"\tpop af\n"
		"\tei\n"
		"\tret\n"
		"Init:\n"
		".wait\tbit 7,(ix+0)\n"
		"\tjr nz,.wait\n"
		"\tld (ix+0),YM_DAC_ENABLE\n"
		"\tld (ix+1),$80\n"
		"\tei\n"
		"MainLoop:\n"
		"\thalt\n"
		"\tjr MainLoop\n"
		"Tick:\tdb 0\n"
		"Z80_StackTop EQU $1FF0\n"
		"Z80_End:\n";

	const char* c_Macros =
		"; macros.inc\n"
		"vdpreg\tmacro reg,value\n"
		"\tmove.w\t#$8000+(\\reg<<8)+(\\value&$FF),(VDP_CTRL).l\n"
		"\tendm\n"
		"\n"
		"stopz80\tmacro\n"
		"\tmove.w\t#$100,(Z80_BUSREQ).l\n"
		".wait\\@\tbtst\t#0,(Z80_BUSREQ).l\n"
		"\tbne.s\t.wait\\@\n"
		"\tendm\n"
		"\n"
		"; Length-prefixed text, SNASM68K style: reserve the length word, then go back and fill it in.\n"
		"text\tmacro\n"
		"@start\t=\t*\n"
		"\tdc.w\t0\n"
		"\tdc.b\t\\1\n"
		"\tif\t*&1\n"
		"\tdc.b\t0\n"
		"\tendif\n"
		"@end\t=\t*\n"
		"\torg\t@start\n"
		"\tdc.w\t@end-@start\n"
		"\torg\t@end\n"
		"\tendm\n";

	const char* c_Hardware =
		"; hardware.inc\n"
		"VDP_DATA\tequ\t$C00000\n"
		"VDP_CTRL\tequ\t$C00004\n"
		"Z80_RAM\t\tequ\t$A00000\n"
		"Z80_BUSREQ\tequ\t$A11100\n"
		"Z80_RESET\tequ\t$A11200\n"
		"\trsset\t$FFFF8000\n"
		"FrameCount\trs.l\t1\n"
		"PadState\trs.w\t1\n"
		"RamRoutine\trs.b\t32\n"
		"StackTop\tequ\t$FFFFFE00\n";

	const char* c_Program =
		"; A small but complete Mega Drive program.\n"
		"\tinclude\t\"include/hardware.inc\"\n"
		"\tinclude\tinclude\\macros.inc\n"
		"\n"
		"\torg\t0\n"
		"Vectors:\n"
		"\tdc.l\tStackTop,EntryPoint\n"
		"\trept\t26\n"
		"\tdc.l\tErrorTrap\n"
		"\tendr\n"
		"\tdc.l\tHBlank\n"
		"\tdc.l\tErrorTrap\n"
		"\tdc.l\tVBlank\n"
		"\tdcb.l\t33,ErrorTrap\n"
		"\n"
		"Header:\n"
		"\tdc.b\t'SEGA MEGA DRIVE '\n"
		"\tdc.b\t'(C)TEST 2026.DEC'\n"
		"\tdc.b\t'SLAPSHOT ASSEMBLER TEST PROGRAM                 '\n"
		"\tdc.b\t'SLAPSHOT ASSEMBLER TEST PROGRAM                 '\n"
		"\tdc.b\t'GM 00000000-00'\n"
		"\tdc.w\t0\n"
		"\tdc.b\t'J               '\n"
		"\tdc.l\tVectors,RomEnd-1\n"
		"\tdc.l\t$FF0000,$FFFFFF\n"
		"\tdcb.b\t12,' '\n"
		"\tdcb.b\t12,' '\n"
		"\tdcb.b\t40,' '\n"
		"\tdc.b\t'JUE             '\n"
		"\n"
		"EntryPoint:\n"
		"\tmove.w\t#$2700,sr\n"
		"\ttst.l\t($A10008).l\n"
		"\tbne.s\t.warm\n"
		"\ttst.w\t($A1000C).l\n"
		".warm\n"
		"\tlea\t(StackTop).w,sp\n"
		"\tbsr.w\tLoadZ80\n"
		"\tbsr.w\tInitVdp\n"
		"\tbsr.w\tCopyRamRoutine\n"
		"\tmove.w\t#$2000,sr\n"
		"MainLoop:\n"
		"\tstop\t#$2000\n"
		"\taddq.l\t#1,(FrameCount).w\n"
		"\tjsr\t(RamRoutine).w\n"
		"\tbra.s\tMainLoop\n"
		"\n"
		"InitVdp:\n"
		"\tlea\tVdpTable(pc),a0\n"
		"\tmoveq\t#VdpTableEnd-VdpTable-1,d0\n"
		"\tmove.w\t#$8000,d1\n"
		".next\tmove.b\t(a0)+,d1\n"
		"\tmove.w\td1,(VDP_CTRL).l\n"
		"\taddi.w\t#$100,d1\n"
		"\tdbf\td0,.next\n"
		"\tvdpreg\t15,2\n"
		"\tmove.l\t#$C0000000,(VDP_CTRL).l\n"
		"\tmove.w\t#$0E00,(VDP_DATA).l\n"
		"\trts\n"
		"\n"
		"LoadZ80:\n"
		"\tstopz80\n"
		"\tlea\tZ80Driver(pc),a0\n"
		"\tlea\t(Z80_RAM).l,a1\n"
		"\tmove.w\t#Z80DriverEnd-Z80Driver-1,d0\n"
		".copy\tmove.b\t(a0)+,(a1)+\n"
		"\tdbf\td0,.copy\n"
		"\tmove.w\t#0,(Z80_BUSREQ).l\n"
		"\trts\n"
		"\n"
		"CopyRamRoutine:\n"
		"\tlea\tRamSource(pc),a0\n"
		"\tlea\t(RamRoutine).w,a1\n"
		"\tmoveq\t#(RamSourceEnd-RamSource)/2-1,d0\n"
		".copy\tmove.w\t(a0)+,(a1)+\n"
		"\tdbf\td0,.copy\n"
		"\trts\n"
		"\n"
		"; Code that runs from RAM, assembled for its run address.\n"
		"RamSource:\n"
		"\tobj\tRamRoutine\n"
		"RamEntry:\n"
		"\tlea\tRamData(pc),a0\n"
		"\tmove.w\t(a0),(PadState).w\n"
		"\tjmp\t(RamReturn).w\n"
		"RamReturn:\n"
		"\trts\n"
		"RamData:\tdc.w\t$1234\n"
		"\tobjend\n"
		"RamSourceEnd:\n"
		"\n"
		"HBlank:\n"
		"VBlank:\n"
		"\trte\n"
		"ErrorTrap:\n"
		"\tnop\n"
		"\tbra.s\tErrorTrap\n"
		"\n"
		"VdpTable:\n"
		"\tdc.b\t$04,$14,$30,$3C,$07,$6C,$00,$00\n"
		"\tdc.b\t$00,$00,$FF,$00,$81,$37,$00,$02\n"
		"VdpTableEnd:\n"
		"\n"
		"Messages:\n"
		"\ttext\t'READY'\n"
		"\ttext\t'GO'\n"
		"MessagesEnd:\n"
		"\n"
		"Z80Driver:\n"
		"\tincbin\t\"build/z80driver.bin\"\n"
		"Z80DriverEnd:\n"
		"\teven\n"
		"RomEnd:\n"
		"\tend\n";

}

TEST_CASE("A Mega Drive program with vectors, header, macros, includes and an embedded Z80 driver assembles end to end")
{
	// 1. The Z80 driver.
	AssemblyResult driver = Z80Assembler().AssembleSource(c_Z80Driver, "sound/driver.z80");
	INFO(FirstError(driver));
	REQUIRE(driver.Success);
	CHECK(driver.Origin == 0);
	CHECK(SymbolValue(driver, "Vblank") == 0x38);
	CHECK(SymbolValue(driver, "Z80_StackTop") == 0x1FF0);
	// di / ld sp,$1FF0 / im 1 / ld ix,$4000 / jr Init
	const std::vector<uint8_t> expectedStart = { 0xF3, 0x31, 0xF0, 0x1F, 0xED, 0x56, 0xDD, 0x21, 0x00, 0x40, 0x18 };
	REQUIRE(driver.Binary.size() > 0x40);
	CHECK(std::vector<uint8_t>(driver.Binary.begin(), driver.Binary.begin() + 11) == expectedStart);
	// The jr at $0A lands on Init.
	int64_t init = SymbolValue(driver, "Init");
	CHECK(init == 0x0C + static_cast<int8_t>(driver.Binary[0x0B]));
	// Vblank at $38: push af / ld a,(Tick)
	int64_t tick = SymbolValue(driver, "Tick");
	CHECK(driver.Binary[0x38] == 0xF5);
	CHECK(driver.Binary[0x39] == 0x3A);
	CHECK(driver.Binary[0x3A] == (tick & 0xFF));
	CHECK(driver.Binary[0x3B] == (tick >> 8));
	// Init: bit 7,(ix+0) / jr nz,-6
	CHECK(driver.Binary[static_cast<size_t>(init)] == 0xDD);
	CHECK(driver.Binary[static_cast<size_t>(init) + 3] == 0x7E);
	CHECK(driver.Binary[static_cast<size_t>(init) + 4] == 0x20);
	CHECK(driver.Binary[static_cast<size_t>(init) + 5] == 0xFA);
	CHECK(SymbolValue(driver, "Z80_End") == static_cast<int64_t>(driver.Binary.size()));

	// 2. The 68000 program, which includes the driver image.
	std::map<std::string, std::vector<uint8_t>> files;
	files["src/include/hardware.inc"] = std::vector<uint8_t>(c_Hardware, c_Hardware + std::string_view(c_Hardware).size());
	files["src/include/macros.inc"] = std::vector<uint8_t>(c_Macros, c_Macros + std::string_view(c_Macros).size());
	files["src/build/z80driver.bin"] = driver.Binary;
	AssemblerOptions options;
	options.ReadFile = [&files](const std::filesystem::path& path) -> std::optional<std::vector<uint8_t>>
	{
		auto iterator = files.find(path.generic_string());
		if (iterator == files.end())
			return std::nullopt;
		return iterator->second;
	};

	AssemblyResult rom = M68000Assembler().AssembleSource(c_Program, "src/main.asm", options);
	INFO(FirstError(rom));
	REQUIRE(rom.Success);
	CHECK(rom.Diagnostics.empty());
	CHECK(rom.Origin == 0);

	const std::vector<uint8_t>& image = rom.Binary;
	int64_t entry = SymbolValue(rom, "EntryPoint");
	int64_t romEnd = SymbolValue(rom, "RomEnd");

	// Layout: 64 vectors, then a 256-byte header, then code.
	CHECK(SymbolValue(rom, "Header") == 0x100);
	CHECK(entry == 0x200);
	CHECK(romEnd == static_cast<int64_t>(image.size()));
	CHECK((romEnd & 1) == 0);

	// Vectors
	CHECK(Read32(image, 0) == 0xFFFFFE00u);
	CHECK(Read32(image, 4) == 0x200u);
	int64_t errorTrap = SymbolValue(rom, "ErrorTrap");
	CHECK(Read32(image, 8) == static_cast<uint32_t>(errorTrap));
	CHECK(Read32(image, 0x70) == static_cast<uint32_t>(SymbolValue(rom, "HBlank")));
	CHECK(Read32(image, 0x74) == static_cast<uint32_t>(errorTrap));
	CHECK(Read32(image, 0x78) == static_cast<uint32_t>(SymbolValue(rom, "VBlank")));
	CHECK(Read32(image, 0xFC) == static_cast<uint32_t>(errorTrap));

	// Header
	CHECK(std::string(image.begin() + 0x100, image.begin() + 0x110) == "SEGA MEGA DRIVE ");
	CHECK(Read32(image, 0x1A0) == 0u);
	CHECK(Read32(image, 0x1A4) == static_cast<uint32_t>(romEnd - 1));
	CHECK(Read32(image, 0x1A8) == 0xFF0000u);
	CHECK(std::string(image.begin() + 0x1F0, image.begin() + 0x1F3) == "JUE");

	// Entry: move.w #$2700,sr / tst.l ($A10008).l / bne.s +6 / tst.w ($A1000C).l / lea (StackTop).w,sp
	const std::vector<uint8_t> expectedEntry =
	{
		0x46, 0xFC, 0x27, 0x00, 0x4A, 0xB9, 0x00, 0xA1, 0x00, 0x08, 0x66, 0x06, 0x4A, 0x79, 0x00, 0xA1, 0x00, 0x0C,
		0x4F, 0xF8, 0xFE, 0x00,
	};
	CHECK(std::vector<uint8_t>(image.begin() + 0x200, image.begin() + 0x200 + 22) == expectedEntry);

	// bsr.w LoadZ80 at $216: the displacement is relative to $218.
	CHECK(Read16(image, 0x216) == 0x6100u);
	CHECK(0x218 + static_cast<int16_t>(Read16(image, 0x218)) == SymbolValue(rom, "LoadZ80"));

	// MainLoop: stop #$2000 / addq.l #1,(FrameCount).w / jsr (RamRoutine).w / bra.s MainLoop
	size_t mainLoop = static_cast<size_t>(SymbolValue(rom, "MainLoop"));
	const std::vector<uint8_t> expectedMainLoop = { 0x4E, 0x72, 0x20, 0x00, 0x52, 0xB8, 0x80, 0x00, 0x4E, 0xB8, 0x80, 0x06, 0x60, 0xF2 };
	CHECK(std::vector<uint8_t>(image.begin() + mainLoop, image.begin() + mainLoop + 14) == expectedMainLoop);

	// RAM layout from rs
	CHECK(SymbolValue(rom, "FrameCount") == 0xFFFF8000ll);
	CHECK(SymbolValue(rom, "PadState") == 0xFFFF8004ll);
	CHECK(SymbolValue(rom, "RamRoutine") == 0xFFFF8006ll);

	// InitVdp: lea VdpTable(pc),a0 points at the table; moveq loads the count - 1.
	size_t initVdp = static_cast<size_t>(SymbolValue(rom, "InitVdp"));
	CHECK(Read16(image, initVdp) == 0x41FAu);
	CHECK(static_cast<int64_t>(initVdp) + 2 + static_cast<int16_t>(Read16(image, initVdp + 2)) == SymbolValue(rom, "VdpTable"));
	CHECK(Read16(image, initVdp + 4) == 0x700Fu);
	// The vdpreg macro: move.w #$8F02,(VDP_CTRL).l
	size_t macroCall = initVdp + 4 + 2 + 4 + 2 + 6 + 4 + 4;
	const std::vector<uint8_t> expectedVdpReg = { 0x33, 0xFC, 0x8F, 0x02, 0x00, 0xC0, 0x00, 0x04 };
	CHECK(std::vector<uint8_t>(image.begin() + macroCall, image.begin() + macroCall + 8) == expectedVdpReg);

	// The stopz80 macro's local label is unique (second macro invocation in the file) and scoped to LoadZ80.
	size_t loadZ80 = static_cast<size_t>(SymbolValue(rom, "LoadZ80"));
	CHECK(SymbolValue(rom, "LoadZ80.wait_2") == static_cast<int64_t>(loadZ80) + 8);
	// btst #0,(Z80_BUSREQ).l / bne.s back to it
	CHECK(Read16(image, loadZ80 + 8) == 0x0839u);
	CHECK(Read16(image, loadZ80 + 16) == 0x66F6u);

	// Code assembled with obj runs at RamRoutine but is stored in ROM at RamSource.
	size_t ramSource = static_cast<size_t>(SymbolValue(rom, "RamSource"));
	CHECK(SymbolValue(rom, "RamEntry") == 0xFFFF8006ll);
	CHECK(SymbolValue(rom, "RamReturn") == 0xFFFF8006ll + 12);
	CHECK(SymbolValue(rom, "RamData") == 0xFFFF8006ll + 14);
	// lea RamData(pc),a0 / move.w (a0),(PadState).w / jmp (RamReturn).w / rts / dc.w $1234
	const std::vector<uint8_t> expectedRam = { 0x41, 0xFA, 0x00, 0x0C, 0x31, 0xD0, 0x80, 0x04, 0x4E, 0xF8, 0x80, 0x12, 0x4E, 0x75, 0x12, 0x34 };
	CHECK(std::vector<uint8_t>(image.begin() + ramSource, image.begin() + ramSource + 16) == expectedRam);
	CHECK(SymbolValue(rom, "RamSourceEnd") == static_cast<int64_t>(ramSource) + 16);

	// Length-prefixed text written by going back with org.
	size_t messages = static_cast<size_t>(SymbolValue(rom, "Messages"));
	CHECK(Read16(image, messages) == 8u);
	CHECK(std::string(image.begin() + messages + 2, image.begin() + messages + 7) == "READY");
	CHECK(image[messages + 7] == 0);
	CHECK(Read16(image, messages + 8) == 4u);
	CHECK(std::string(image.begin() + messages + 10, image.begin() + messages + 12) == "GO");
	CHECK(SymbolValue(rom, "MessagesEnd") == static_cast<int64_t>(messages) + 12);

	// The Z80 driver is embedded byte for byte.
	size_t z80 = static_cast<size_t>(SymbolValue(rom, "Z80Driver"));
	CHECK(SymbolValue(rom, "Z80DriverEnd") - SymbolValue(rom, "Z80Driver") == static_cast<int64_t>(driver.Binary.size()));
	CHECK(std::vector<uint8_t>(image.begin() + z80, image.begin() + z80 + driver.Binary.size()) == driver.Binary);

	// Every source map entry lies inside the image or the RAM routine, and names a known file.
	uint64_t mapped = 0;
	for (const SourceMapEntry& entry : rom.SourceMap)
	{
		bool inRom = entry.Address + entry.Length <= image.size();
		bool inRam = entry.Address >= 0xFFFF8006u;
		CHECK((inRom || inRam));
		CHECK((entry.File == "src/main.asm" || entry.File == "src/include/macros.inc"));
		CHECK(entry.Line > 0);
		mapped += entry.Length;
	}
	// The two patched length words are written twice; everything else exactly once.
	CHECK(mapped == image.size() + 4);
}

TEST_CASE("Assembling the same source twice gives identical results")
{
	std::string source = "Start:\tlea Data(pc),a0\n\tmoveq #3,d0\n.loop\tmove.b (a0)+,d1\n\tdbf d0,.loop\n\trts\nData:\tdc.b 1,2,3,4\n";
	AssemblyResult first = M68000Assembler().AssembleSource(source, "a.asm");
	AssemblyResult second = M68000Assembler().AssembleSource(source, "a.asm");
	REQUIRE(first.Success);
	CHECK(first.Binary == second.Binary);
	CHECK(first.Symbols.size() == second.Symbols.size());
	const std::vector<uint8_t> expected = { 0x41, 0xFA, 0x00, 0x0C, 0x70, 0x03, 0x12, 0x18, 0x51, 0xC8, 0xFF, 0xFC, 0x4E, 0x75, 1, 2, 3, 4 };
	CHECK(first.Binary == expected);
}

// ---------------------------------------------------------------------------------------------------
// Robustness
// ---------------------------------------------------------------------------------------------------

namespace {

	// Builds source out of fragments that are individually meaningful, so the fuzz reaches deep into the
	// directive, macro and operand code instead of failing on the first character.
	std::string RandomSource(std::mt19937& random, bool z80)
	{
		static const char* c_Fragments[] =
		{
			"move", "move.w", "move.l", "add", "lea", "jmp", "bra.s", "dc.b", "dc.w", "dc.l", "ds.b", "dcb.w", "rept", "endr", "macro",
			"endm", "if", "else", "elseif", "endif", "endc", "ifd", "ifc", "while", "endw", "include", "incbin", "org", "equ", "=", "set",
			"rs.w", "rsset", "even", "align", "cnop", "obj", "objend", "opt", "inform", "end", "mexit", "shift", "equr", "reg", "movem.l",
			"ld", "jr", "jp", "db", "dw", "bit", "push", "ex", "out", "(ix+", "(hl)", "af'", "af,af'", "nz,",
			"d0", "d7", "a0", "sp", "(a0)", "(a0)+", "-(sp)", "4(a0)", "(4,a0,d1.w)", "(pc)", "#", "#$FF", "$", "%101", "@7", "@loc", ".loc",
			"Label", "Label:", "M1", "\\1", "\\2", "\\@", "\\0", "narg", "*", "+", "-", "/", "<<", ">>", "&", "|", "^", "~", "!", "=", "<>",
			"(", ")", "((", "))", ",", ",,", ".w", ".l", ".b", ":", ";", "'", "\"", "'A'", "'unterminated", "<", ">", "0", "1", "65536",
			"-1", "$FFFFFFFF", "99999999999999999999", "d0-d3/a0", "self.asm", "blob.bin", "\\", "\t", " ", " ", "\t", "\n", "\n", "\n",
		};
		const size_t fragmentCount = sizeof(c_Fragments) / sizeof(c_Fragments[0]);
		std::string source;
		uint32_t tokens = 20 + random() % 400;
		for (uint32_t index = 0; index < tokens; index++)
		{
			uint32_t choice = random() % 100;
			if (choice < 85)
			{
				source += c_Fragments[random() % fragmentCount];
				if (random() % 3 != 0)
					source += random() % 2 == 0 ? ' ' : '\t';
			}
			else if (choice < 95)
				source.push_back(static_cast<char>(random() % 256));
			else
				source += z80 ? "\n\tnop\n" : "\n\trts\n";
		}
		return source;
	}

}

TEST_CASE("Random garbage only ever produces diagnostics")
{
	std::mt19937 random(0x534C4150);
	AssemblerOptions options;
	// Small limits keep hostile loops short; the point is that every limit holds.
	options.MaxStatements = 20000;
	options.MaxOutputSize = 1 << 16;
	options.MaxRepeatCount = 500;
	options.MaxLineLength = 2048;
	std::string selfInclude;
	options.ReadFile = [&selfInclude](const std::filesystem::path& path) -> std::optional<std::vector<uint8_t>>
	{
		std::string name = path.filename().generic_string();
		if (name == "self.asm")
			return std::vector<uint8_t>(selfInclude.begin(), selfInclude.end());
		if (name == "blob.bin")
			return std::vector<uint8_t>(37, 0xA5);
		return std::nullopt;
	};

	uint32_t failed = 0;
	uint32_t succeeded = 0;
	for (uint32_t iteration = 0; iteration < 1500; iteration++)
	{
		bool z80 = iteration % 3 == 2;
		std::string source = RandomSource(random, z80);
		selfInclude = source;
		AssemblyResult result = z80 ? Z80Assembler().AssembleSource(source, "fuzz.asm", options) : M68000Assembler().AssembleSource(source, "fuzz.asm", options);

		bool hasError = false;
		for (const AssemblerDiagnostic& diagnostic : result.Diagnostics)
		{
			hasError = hasError || diagnostic.Severity == DiagnosticSeverity::Error;
			// Every diagnostic is attributed and has text.
			if (diagnostic.Message.empty() || diagnostic.File.empty())
				FAIL_CHECK("diagnostic without message or file in iteration " << iteration);
		}
		if (result.Success == hasError)
			FAIL_CHECK("Success disagrees with the diagnostics in iteration " << iteration);
		if (result.Binary.size() > options.MaxOutputSize)
			FAIL_CHECK("output exceeds MaxOutputSize in iteration " << iteration);
		if (result.Diagnostics.size() > options.MaxErrors + 2000)
			FAIL_CHECK("unbounded diagnostics in iteration " << iteration);
		failed += result.Success ? 0 : 1;
		succeeded += result.Success ? 1 : 0;
	}
	// Nearly everything random is wrong; the count shows the loop really assembled something.
	CHECK(failed > 1000);
	CHECK(failed + succeeded == 1500);
}

TEST_CASE("Mutated valid programs only ever produce diagnostics")
{
	std::mt19937 random(0x4D444153);
	AssemblerOptions options;
	options.MaxStatements = 50000;
	options.MaxOutputSize = 1 << 18;
	options.ReadFile = [](const std::filesystem::path&) -> std::optional<std::vector<uint8_t>> { return std::nullopt; };

	const std::string programs[] = { std::string(c_Macros) + c_Hardware + c_Program, c_Z80Driver };
	for (uint32_t iteration = 0; iteration < 600; iteration++)
	{
		bool z80 = iteration % 4 == 3;
		std::string source = programs[z80 ? 1 : 0];
		uint32_t mutations = 1 + random() % 8;
		for (uint32_t mutation = 0; mutation < mutations && !source.empty(); mutation++)
		{
			size_t position = random() % source.size();
			switch (random() % 4)
			{
				case 0: source[position] = static_cast<char>(random() % 256); break;
				case 1: source.erase(position, 1 + random() % 20); break;
				case 2: source.insert(position, source.substr(random() % source.size(), random() % 40)); break;
				default: source.insert(position, 1, "\n\t,()'\"\\#$:;<>"[random() % 14]); break;
			}
		}
		AssemblyResult result = z80 ? Z80Assembler().AssembleSource(source, "mutated.asm", options) : M68000Assembler().AssembleSource(source, "mutated.asm", options);
		bool hasError = false;
		for (const AssemblerDiagnostic& diagnostic : result.Diagnostics)
			hasError = hasError || diagnostic.Severity == DiagnosticSeverity::Error;
		if (result.Success == hasError)
			FAIL_CHECK("Success disagrees with the diagnostics in iteration " << iteration);
	}
}
