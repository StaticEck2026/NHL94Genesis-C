#include <doctest/doctest.h>

#include "Slapshot/MegaDrive/Z80Disassembler.h"
#include "Slapshot/MegaDrive/Z80.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <string>
#include <vector>

using namespace Slapshot::MegaDrive;

namespace {
	// Disassembles `bytes` as if they were located at `address`; anything beyond them reads 0.
	Z80Instruction Disassemble(const std::vector<uint8_t>& bytes, uint16_t address = 0x4000)
	{
		const auto read = [&bytes, address](uint16_t location) -> uint8_t
		{
			const uint16_t offset = static_cast<uint16_t>(location - address);
			return offset < bytes.size() ? bytes[offset] : 0x00;
		};
		return DisassembleZ80(read, address);
	}

	std::string Text(std::initializer_list<uint8_t> bytes, uint16_t address = 0x4000)
	{
		return Disassemble(bytes, address).Text;
	}

	uint32_t Length(std::initializer_list<uint8_t> bytes)
	{
		return Disassemble(bytes).Length;
	}

	int32_t HexDigit(char digit)
	{
		if (digit >= '0' && digit <= '9')
			return digit - '0';
		if (digit >= 'a' && digit <= 'f')
			return digit - 'a' + 10;
		return -1;
	}
}

TEST_CASE("Z80 disassembler reproduces every documented instruction assembled by z80asm")
{
	// Each line is "hex bytes|source text": text written from instruction templates by
	// tools/GenerateZ80Vectors.py and assembled at $4000 by z80asm.
	std::ifstream file(std::string(SS_TEST_DATA_DIR) + "/Z80/Disassembly.txt");
	REQUIRE(file.is_open());

	uint32_t lines = 0;
	uint32_t failures = 0;
	std::string report;
	std::string line;
	while (std::getline(file, line))
	{
		const size_t separator = line.find('|');
		REQUIRE(separator != std::string::npos);
		REQUIRE(separator % 2 == 0);

		std::vector<uint8_t> bytes;
		for (size_t i = 0; i < separator; i += 2)
		{
			const int32_t high = HexDigit(line[i]);
			const int32_t low = HexDigit(line[i + 1]);
			REQUIRE(high >= 0);
			REQUIRE(low >= 0);
			bytes.push_back(static_cast<uint8_t>((high << 4) | low));
		}
		const std::string expected = line.substr(separator + 1);

		const Z80Instruction instruction = Disassemble(bytes);
		if (instruction.Text != expected || instruction.Length != bytes.size())
		{
			if (failures < 20)
				report += "\n  " + line + " -> " + instruction.Text + " (" + std::to_string(instruction.Length) + " bytes)";
			failures++;
		}
		lines++;
	}

	INFO("mismatches:" << report);
	CHECK(failures == 0);
	CHECK(lines == 826);
}

TEST_CASE("Z80 disassembler formats operands in Zilog syntax with $ hexadecimal")
{
	CHECK(Text({ 0xDD, 0x7E, 0x05 }) == "ld a,(ix+$05)");
	CHECK(Text({ 0xFD, 0x77, 0xFB }) == "ld (iy-$05),a");
	CHECK(Text({ 0xDD, 0x36, 0x80, 0xFF }) == "ld (ix-$80),$ff");
	CHECK(Text({ 0x3E, 0x0A }) == "ld a,$0a");
	CHECK(Text({ 0x21, 0xCD, 0xAB }) == "ld hl,$abcd");
	CHECK(Text({ 0x32, 0x34, 0x12 }) == "ld ($1234),a");
	CHECK(Text({ 0xED, 0x5B, 0x00, 0x80 }) == "ld de,($8000)");
	CHECK(Text({ 0x08 }) == "ex af,af'");
	CHECK(Text({ 0xCB, 0x7E }) == "bit 7,(hl)");
	CHECK(Text({ 0xFF }) == "rst $38");
	CHECK(Text({ 0xDB, 0xFE }) == "in a,($fe)");
}

TEST_CASE("Z80 disassembler reports instruction lengths")
{
	CHECK(Length({ 0x00 }) == 1);
	CHECK(Length({ 0x3E, 0x12 }) == 2);
	CHECK(Length({ 0xC3, 0x00, 0x80 }) == 3);
	CHECK(Length({ 0xCB, 0x00 }) == 2);
	CHECK(Length({ 0xED, 0x44 }) == 2);
	CHECK(Length({ 0xED, 0x43, 0x00, 0x80 }) == 4);
	CHECK(Length({ 0xDD, 0x21, 0x00, 0x80 }) == 4);
	CHECK(Length({ 0xDD, 0x7E, 0x05 }) == 3);
	CHECK(Length({ 0xDD, 0x36, 0x05, 0x12 }) == 4);
	CHECK(Length({ 0xDD, 0xCB, 0x05, 0x46 }) == 4);
	CHECK(Length({ 0xDD, 0xE9 }) == 2);
}

TEST_CASE("Z80 disassembler shows relative branches as absolute targets")
{
	CHECK(Text({ 0x18, 0x00 }, 0x1000) == "jr $1002");
	CHECK(Text({ 0x18, 0xFE }, 0x1000) == "jr $1000");
	CHECK(Text({ 0x10, 0x7F }, 0x1000) == "djnz $1081");
	CHECK(Text({ 0x38, 0x80 }, 0x1000) == "jr c,$0f82");
	// Targets wrap around the 64 KiB address space.
	CHECK(Text({ 0x20, 0x10 }, 0xFFF8) == "jr nz,$000a");
	CHECK(Text({ 0x28, 0xF0 }, 0x0002) == "jr z,$fff4");
}

TEST_CASE("Z80 disassembler reads across the end of the address space")
{
	const auto read = [](uint16_t address) -> uint8_t
	{
		switch (address)
		{
			case 0xFFFF: return 0xC3;
			case 0x0000: return 0x34;
			case 0x0001: return 0x12;
			default: return 0x00;
		}
	};
	const Z80Instruction instruction = DisassembleZ80(read, 0xFFFF);
	CHECK(instruction.Text == "jp $1234");
	CHECK(instruction.Length == 3);
}

TEST_CASE("Z80 disassembler names the undocumented instructions")
{
	CHECK(Text({ 0xCB, 0x30 }) == "sll b");
	CHECK(Text({ 0xCB, 0x36 }) == "sll (hl)");
	CHECK(Text({ 0xDD, 0x26, 0x12 }) == "ld ixh,$12");
	CHECK(Text({ 0xFD, 0x2E, 0x34 }) == "ld iyl,$34");
	CHECK(Text({ 0xDD, 0x7C }) == "ld a,ixh");
	CHECK(Text({ 0xDD, 0x65 }) == "ld ixh,ixl");
	CHECK(Text({ 0xFD, 0x84 }) == "add a,iyh");
	CHECK(Text({ 0xDD, 0x2C }) == "inc ixl");
	CHECK(Text({ 0xFD, 0xBD }) == "cp iyl");
	CHECK(Text({ 0xED, 0x70 }) == "in (c)");
	CHECK(Text({ 0xED, 0x71 }) == "out (c),0");
	CHECK(Text({ 0xED, 0x4C }) == "neg");
	CHECK(Text({ 0xED, 0x55 }) == "retn");
	CHECK(Text({ 0xED, 0x4E }) == "im 0");
	CHECK(Text({ 0xED, 0x7E }) == "im 2");
}

TEST_CASE("Z80 disassembler keeps the real H and L next to an indexed memory operand")
{
	CHECK(Text({ 0xDD, 0x66, 0x01 }) == "ld h,(ix+$01)");
	CHECK(Text({ 0xFD, 0x75, 0x02 }) == "ld (iy+$02),l");
	CHECK(Text({ 0xDD, 0xEB }) == "ex de,hl");
	CHECK(Text({ 0xDD, 0x00 }) == "nop");
	CHECK(Length({ 0xDD, 0x00 }) == 2);
}

TEST_CASE("Z80 disassembler shows the register copy of undocumented DDCB instructions")
{
	CHECK(Text({ 0xDD, 0xCB, 0x05, 0x06 }) == "rlc (ix+$05)");
	CHECK(Text({ 0xDD, 0xCB, 0x05, 0x00 }) == "rlc (ix+$05),b");
	CHECK(Text({ 0xFD, 0xCB, 0xFF, 0x37 }) == "sll (iy-$01),a");
	CHECK(Text({ 0xDD, 0xCB, 0x10, 0xC1 }) == "set 0,(ix+$10),c");
	CHECK(Text({ 0xFD, 0xCB, 0x10, 0xBD }) == "res 7,(iy+$10),l");
	// BIT never stores, whatever the register field says.
	CHECK(Text({ 0xDD, 0xCB, 0x10, 0x47 }) == "bit 0,(ix+$10)");
}

TEST_CASE("Z80 disassembler shows bytes that are not instructions as data")
{
	CHECK(Text({ 0xED, 0x00 }) == "db $ed,$00");
	CHECK(Text({ 0xED, 0x77 }) == "db $ed,$77");
	CHECK(Text({ 0xED, 0xA4 }) == "db $ed,$a4");
	CHECK(Text({ 0xED, 0xFF }) == "db $ed,$ff");
	CHECK(Length({ 0xED, 0x00 }) == 2);

	// A prefix in front of another prefix stands alone.
	CHECK(Text({ 0xDD, 0xFD, 0x21, 0x00, 0x00 }) == "db $dd");
	CHECK(Length({ 0xDD, 0xFD, 0x21, 0x00, 0x00 }) == 1);
	CHECK(Text({ 0xFD, 0xED, 0x44 }) == "db $fd");
	CHECK(Length({ 0xFD, 0xDD }) == 1);
}

TEST_CASE("Z80 disassembler decodes every opcode in every table to a non-empty instruction")
{
	const std::vector<std::vector<uint8_t>> prefixes = { {}, { 0xCB }, { 0xED }, { 0xDD }, { 0xFD }, { 0xDD, 0xCB, 0x12 }, { 0xFD, 0xCB, 0x12 } };
	for (const std::vector<uint8_t>& prefix : prefixes)
	{
		for (uint32_t opcode = 0; opcode < 256; opcode++)
		{
			std::vector<uint8_t> bytes = prefix;
			bytes.push_back(static_cast<uint8_t>(opcode));
			bytes.insert(bytes.end(), { 0x34, 0x12, 0x56 });
			const Z80Instruction instruction = Disassemble(bytes);
			CAPTURE(prefix.size());
			CAPTURE(opcode);
			CHECK_FALSE(instruction.Text.empty());
			CHECK(instruction.Length >= 1);
			CHECK(instruction.Length <= 4);
		}
	}
}

TEST_CASE("Z80 disassembler lengths agree with how far the CPU advances PC for every opcode")
{
	class Ram : public Z80Bus
	{
	public:
		uint8_t Read(uint16_t address) override { return Memory[address]; }
		void Write(uint16_t address, uint8_t value) override { Memory[address] = value; }

		std::array<uint8_t, 0x10000> Memory{};
	};

	const auto transfersControl = [](const std::string& text)
	{
		for (const char* mnemonic : { "jp", "jr", "call", "ret", "rst", "djnz" })
		{
			if (text.rfind(mnemonic, 0) == 0)
				return true;
		}
		// A repeating block instruction steps PC back onto itself.
		for (const char* mnemonic : { "ldir", "lddr", "cpir", "cpdr", "inir", "indr", "otir", "otdr" })
		{
			if (text == mnemonic)
				return true;
		}
		return false;
	};

	const std::vector<std::vector<uint8_t>> prefixes = { {}, { 0xCB }, { 0xED }, { 0xDD }, { 0xFD }, { 0xDD, 0xCB, 0x12 }, { 0xFD, 0xCB, 0x12 } };
	uint32_t compared = 0;
	for (const std::vector<uint8_t>& prefix : prefixes)
	{
		for (uint32_t opcode = 0; opcode < 256; opcode++)
		{
			Ram ram;
			std::vector<uint8_t> bytes = prefix;
			bytes.push_back(static_cast<uint8_t>(opcode));
			bytes.insert(bytes.end(), { 0x34, 0x12, 0x56 });
			for (size_t i = 0; i < bytes.size(); i++)
				ram.Memory[0x4000 + i] = bytes[i];

			const Z80Instruction instruction = Disassemble(bytes);
			if (transfersControl(instruction.Text))
				continue;

			Z80 cpu(ram);
			Z80State state;
			state.PC = 0x4000;
			state.SP = 0x9000;
			cpu.SetState(state);
			cpu.Step();

			CAPTURE(prefix.size());
			CAPTURE(opcode);
			CAPTURE(instruction.Text);
			CHECK(cpu.GetState().PC == 0x4000 + instruction.Length);
			compared++;
		}
	}
	// Everything except the control transfers: at least 1500 of the 1792 encodings.
	CHECK(compared > 1500);
}
