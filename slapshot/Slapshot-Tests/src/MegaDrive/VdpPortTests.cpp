#include "VdpTestFixture.h"

#include <doctest/doctest.h>

using namespace Slapshot::MegaDrive;
using namespace Slapshot::MegaDrive::VdpTest;

namespace {
	// Arms a DMA: length in words/bytes, source as a 68000 byte address (or VRAM address for a copy),
	// mode in the top two bits of register 23.
	void SetupDma(VdpFixture& f, uint32_t length, uint32_t source, uint32_t modeBits)
	{
		f.Reg(1, 0x54);
		f.Reg(19, length & 0xFF);
		f.Reg(20, (length >> 8) & 0xFF);
		if (modeBits == 0xC0)
		{
			f.Reg(21, source & 0xFF);
			f.Reg(22, (source >> 8) & 0xFF);
			f.Reg(23, 0xC0);
		}
		else
		{
			f.Reg(21, (source >> 1) & 0xFF);
			f.Reg(22, (source >> 9) & 0xFF);
			f.Reg(23, ((source >> 17) & 0x7F) | modeBits);
		}
	}

	constexpr uint32_t c_DmaVram = 0x21;
	constexpr uint32_t c_DmaCram = 0x23;
	constexpr uint32_t c_DmaVsram = 0x25;
	constexpr uint32_t c_DmaCopy = 0x30;
}

TEST_SUITE("Vdp ports")
{
	TEST_CASE("A register write word stores the low byte in the addressed register")
	{
		VdpFixture f;
		for (uint32_t index = 0; index < 24; index++)
		{
			// 0xA4 + index keeps mode 5 selected when register 1 is reached.
			f.Reg(index, 0xA4 + index);
			CHECK(f.Video.GetRegister(index) == 0xA4 + index);
		}
	}

	TEST_CASE("Register numbers above 23 are ignored")
	{
		VdpFixture f;
		for (uint32_t index = 24; index < 32; index++)
			f.Reg(index, 0xFF);
		CHECK(f.Video.GetRegister(24) == 0);
		CHECK(f.Video.GetRegister(1000) == 0);
		CHECK(f.Video.GetRegister(23) == 0);
	}

	TEST_CASE("Before mode 5 is selected only registers 0 to 10 can be written")
	{
		Vdp vdp;
		vdp.WriteControl(0x8F02);
		CHECK(vdp.GetRegister(15) == 0);
		vdp.WriteControl(0x8A55);
		CHECK(vdp.GetRegister(10) == 0x55);
		vdp.WriteControl(0x8104);
		vdp.WriteControl(0x8F02);
		CHECK(vdp.GetRegister(15) == 2);
	}

	TEST_CASE("Words written to VRAM read back through the data port")
	{
		VdpFixture f;
		f.VramWords(0x1000, { 0x1234, 0x5678, 0x9ABC });
		CHECK(f.Video.GetVRAM()[0x1000] == 0x12);
		CHECK(f.Video.GetVRAM()[0x1001] == 0x34);
		CHECK(f.Video.GetVRAM()[0x1005] == 0xBC);

		f.SetVramRead(0x1000);
		CHECK(f.Video.ReadData() == 0x1234);
		CHECK(f.Video.ReadData() == 0x5678);
		CHECK(f.Video.ReadData() == 0x9ABC);
	}

	TEST_CASE("The command address reaches all 64 KB through the second word's low bits")
	{
		VdpFixture f;
		f.VramWord(0x0010, 0x1111);
		f.VramWord(0x4010, 0x2222);
		f.VramWord(0x8010, 0x3333);
		f.VramWord(0xC010, 0x4444);
		CHECK(f.Video.GetVRAM()[0x0010] == 0x11);
		CHECK(f.Video.GetVRAM()[0x4010] == 0x22);
		CHECK(f.Video.GetVRAM()[0x8010] == 0x33);
		CHECK(f.Video.GetVRAM()[0xC010] == 0x44);
	}

	TEST_CASE("The address advances by register 15 after every data port access")
	{
		VdpFixture f;
		f.Reg(15, 4);
		f.VramWords(0x2000, { 0x0102, 0x0304, 0x0506 });
		CHECK(f.Video.GetVRAM()[0x2000] == 0x01);
		CHECK(f.Video.GetVRAM()[0x2002] == 0x00);
		CHECK(f.Video.GetVRAM()[0x2004] == 0x03);
		CHECK(f.Video.GetVRAM()[0x2008] == 0x05);

		f.SetVramRead(0x2000);
		CHECK(f.Video.ReadData() == 0x0102);
		CHECK(f.Video.ReadData() == 0x0304);
		CHECK(f.Video.ReadData() == 0x0506);
	}

	TEST_CASE("With auto-increment 0 every write lands on the same address")
	{
		VdpFixture f;
		f.Reg(15, 0);
		f.VramWords(0x2000, { 0x1111, 0x2222 });
		CHECK(f.Video.GetVRAM()[0x2000] == 0x22);
		CHECK(f.Video.GetVRAM()[0x2002] == 0x00);
	}

	TEST_CASE("The address wraps from the top of VRAM to the bottom")
	{
		VdpFixture f;
		f.VramWords(0xFFFE, { 0xAABB, 0xCCDD });
		CHECK(f.Video.GetVRAM()[0xFFFE] == 0xAA);
		CHECK(f.Video.GetVRAM()[0xFFFF] == 0xBB);
		CHECK(f.Video.GetVRAM()[0x0000] == 0xCC);
		CHECK(f.Video.GetVRAM()[0x0001] == 0xDD);
	}

	TEST_CASE("A VRAM write to an odd address stores the word byte-swapped")
	{
		VdpFixture f;
		f.VramWord(0x2001, 0x1234);
		CHECK(f.Video.GetVRAM()[0x2000] == 0x34);
		CHECK(f.Video.GetVRAM()[0x2001] == 0x12);
		CHECK(f.Video.GetVRAM()[0x2002] == 0x00);

		f.SetVramRead(0x2000);
		CHECK(f.Video.ReadData() == 0x3412);
	}

	TEST_CASE("With auto-increment 1 consecutive words overlap byte by byte")
	{
		VdpFixture f;
		f.Reg(15, 1);
		f.VramWords(0x2000, { 0xAABB, 0xCCDD });
		// First word: AA at $2000, BB at $2001. Second word at $2001: CC at $2001, DD at $2000.
		CHECK(f.Video.GetVRAM()[0x2000] == 0xDD);
		CHECK(f.Video.GetVRAM()[0x2001] == 0xCC);
	}

	TEST_CASE("A VRAM read from an odd address returns the word that contains it")
	{
		VdpFixture f;
		f.VramWord(0x3000, 0xBEEF);
		f.SetVramRead(0x3001);
		CHECK(f.Video.ReadData() == 0xBEEF);
	}

	TEST_CASE("Data reads return the value fetched when the read was set up")
	{
		VdpFixture f;
		f.VramWords(0x1000, { 0x1111, 0x2222, 0x3333 });
		f.SetVramRead(0x1000);

		// The first two words are overwritten behind the port's back. The first was already fetched by
		// the command; the second is fetched by the first read.
		f.Video.WriteVRAM16(0x1000, 0xAAAA);
		f.Video.WriteVRAM16(0x1002, 0xBBBB);
		CHECK(f.Video.ReadData() == 0x1111);

		f.Video.WriteVRAM16(0x1002, 0xCCCC);
		CHECK(f.Video.ReadData() == 0xBBBB);
		CHECK(f.Video.ReadData() == 0x3333);
	}

	TEST_CASE("A data write with a read target selected is dropped but still advances the address")
	{
		VdpFixture f;
		f.VramWords(0x1000, { 0x1111, 0x2222, 0x3333 });
		f.SetVramRead(0x1000);        // fetches $1000, address now $1002
		f.Video.WriteData(0xFFFF);    // dropped, address now $1004
		CHECK(f.Video.ReadData() == 0x1111);
		CHECK(f.Video.ReadData() == 0x3333);
		CHECK(f.Video.GetVRAM()[0x1002] == 0x22);
		CHECK(f.Video.GetVRAM()[0x1003] == 0x22);
	}

	TEST_CASE("A register write does not start a two-word command")
	{
		VdpFixture f;
		f.Reg(15, 2);
		f.Video.WriteControl(0x5000);   // first word of "VRAM write at $1000"
		f.Video.WriteControl(0x0000);
		f.Video.WriteData(0x4242);
		CHECK(f.Video.GetVRAM()[0x1000] == 0x42);
	}

	TEST_CASE("The second command word is not interpreted as a register write")
	{
		VdpFixture f;
		f.Video.WriteControl(0x4000);
		f.Video.WriteControl(0x8F08);   // looks like "register 15 = 8" but is the second word
		CHECK(f.Video.GetRegister(15) == 2);
	}

	TEST_CASE("The pending first command word is dropped by a data write")
	{
		VdpFixture f;
		f.Video.WriteControl(0x4000);
		f.Video.WriteData(0);
		f.Video.WriteControl(0x8F08);
		CHECK(f.Video.GetRegister(15) == 8);
	}

	TEST_CASE("The pending first command word is dropped by a data read")
	{
		VdpFixture f;
		f.Video.WriteControl(0x4000);
		(void)f.Video.ReadData();
		f.Video.WriteControl(0x8F08);
		CHECK(f.Video.GetRegister(15) == 8);
	}

	TEST_CASE("The pending first command word is dropped by a status read")
	{
		VdpFixture f;
		f.Video.WriteControl(0x4000);
		(void)f.Video.ReadStatus();
		f.Video.WriteControl(0x8F08);
		CHECK(f.Video.GetRegister(15) == 8);
	}

	TEST_CASE("CRAM keeps nine bits per colour and reads back through the data port")
	{
		VdpFixture f;
		f.SetCramWrite(0);
		f.Video.WriteData(0xFFFF);
		f.Video.WriteData(0x0A42);
		CHECK(f.Video.GetCRAM()[0] == 0x0EEE);
		CHECK(f.Video.GetCRAM()[1] == 0x0A42);

		f.SetCramRead(0);
		CHECK((f.Video.ReadData() & 0x0EEE) == 0x0EEE);
		CHECK((f.Video.ReadData() & 0x0EEE) == 0x0A42);
	}

	TEST_CASE("CRAM addresses wrap after 64 entries")
	{
		VdpFixture f;
		f.SetCramWrite(0x7E);
		f.Video.WriteData(0x0222);
		f.Video.WriteData(0x0444);
		CHECK(f.Video.GetCRAM()[63] == 0x0222);
		CHECK(f.Video.GetCRAM()[0] == 0x0444);
	}

	TEST_CASE("VSRAM keeps eleven bits per entry and reads back through the data port")
	{
		VdpFixture f;
		f.SetVsramWrite(0);
		f.Video.WriteData(0xFFFF);
		f.Video.WriteData(0x0123);
		CHECK(f.Video.GetVSRAM()[0] == 0x07FF);
		CHECK(f.Video.GetVSRAM()[1] == 0x0123);

		f.SetVsramRead(0);
		CHECK((f.Video.ReadData() & 0x07FF) == 0x07FF);
		CHECK((f.Video.ReadData() & 0x07FF) == 0x0123);
	}

	TEST_CASE("VSRAM writes beyond the 40 entries are ignored")
	{
		VdpFixture f;
		f.SetVsramWrite(39 * 2);
		f.Video.WriteData(0x0111);
		for (uint32_t i = 40; i < 64; i++)
			f.Video.WriteData(0x0222);
		f.Video.WriteData(0x0333);     // wraps to entry 0
		CHECK(f.Video.GetVSRAM()[39] == 0x0111);
		CHECK(f.Video.GetVSRAM()[0] == 0x0333);
		for (uint32_t i = 1; i < 39; i++)
			CHECK(f.Video.GetVSRAM()[i] == 0);
	}

	TEST_CASE("The status register reports an empty FIFO and the video standard")
	{
		VdpFixture f;
		CHECK((f.Video.ReadStatus() & 0x0300) == 0x0200);
		CHECK((f.Video.ReadStatus() & 0x0001) == 0);
		f.Video.SetVideoStandard(VideoStandard::PAL);
		CHECK((f.Video.ReadStatus() & 0x0001) == 1);
	}

	TEST_CASE("68000 to VRAM DMA copies words from the bus")
	{
		VdpFixture f;
		SetupDma(f, 4, 0xFF8000, 0x00);
		f.Command(c_DmaVram, 0x2000);

		REQUIRE(f.Bus.Addresses.size() == 4);
		for (uint32_t i = 0; i < 4; i++)
		{
			const uint32_t address = 0xFF8000 + i * 2;
			CHECK(f.Bus.Addresses[i] == address);
			const uint16_t expected = MockVdpBus::WordAt(address);
			CHECK(f.Video.GetVRAM()[0x2000 + i * 2] == (expected >> 8));
			CHECK(f.Video.GetVRAM()[0x2001 + i * 2] == (expected & 0xFF));
		}
		CHECK(f.Video.GetVRAM()[0x2008] == 0);

		// The length has counted down to zero and the source has moved on.
		CHECK(f.Video.GetRegister(19) == 0);
		CHECK(f.Video.GetRegister(20) == 0);
		CHECK(f.Video.GetRegister(21) == 0x04);
		CHECK(f.Video.GetRegister(22) == 0xC0);
		CHECK((f.Video.ReadStatus() & 0x0002) == 0);
	}

	TEST_CASE("68000 to VRAM DMA honours the auto-increment")
	{
		VdpFixture f;
		f.Reg(15, 4);
		SetupDma(f, 2, 0x001000, 0x00);
		f.Command(c_DmaVram, 0x2000);
		CHECK(f.Video.GetVRAM()[0x2000] == (MockVdpBus::WordAt(0x1000) >> 8));
		CHECK(f.Video.GetVRAM()[0x2002] == 0);
		CHECK(f.Video.GetVRAM()[0x2004] == (MockVdpBus::WordAt(0x1002) >> 8));
	}

	TEST_CASE("68000 to CRAM DMA loads colours")
	{
		VdpFixture f;
		SetupDma(f, 3, 0x012340, 0x00);
		f.Command(c_DmaCram, 0x0020);
		REQUIRE(f.Bus.Addresses.size() == 3);
		for (uint32_t i = 0; i < 3; i++)
			CHECK(f.Video.GetCRAM()[16 + i] == (MockVdpBus::WordAt(0x012340 + i * 2) & 0x0EEE));
		CHECK(f.Video.GetCRAM()[19] == VdpFixture::CramColor(19));
	}

	TEST_CASE("68000 to VSRAM DMA loads scroll values")
	{
		VdpFixture f;
		SetupDma(f, 2, 0x012340, 0x00);
		f.Command(c_DmaVsram, 0x0004);
		REQUIRE(f.Bus.Addresses.size() == 2);
		CHECK(f.Video.GetVSRAM()[2] == (MockVdpBus::WordAt(0x012340) & 0x07FF));
		CHECK(f.Video.GetVSRAM()[3] == (MockVdpBus::WordAt(0x012342) & 0x07FF));
		CHECK(f.Video.GetVSRAM()[4] == 0);
	}

	TEST_CASE("A DMA command does nothing special while DMA is disabled in register 1")
	{
		VdpFixture f;
		SetupDma(f, 4, 0xFF8000, 0x00);
		f.Reg(1, 0x44);
		f.Command(c_DmaVram, 0x2000);
		CHECK(f.Bus.Addresses.empty());
		CHECK(f.Video.GetRegister(19) == 4);

		// It still selected VRAM write at the address.
		f.Video.WriteData(0x7788);
		CHECK(f.Video.GetVRAM()[0x2000] == 0x77);
	}

	TEST_CASE("A 68000 DMA with length 0 transfers 65536 words")
	{
		VdpFixture f;
		SetupDma(f, 0, 0x000000, 0x00);
		f.Command(c_DmaVram, 0x0000);
		REQUIRE(f.Bus.Addresses.size() == 65536);
		CHECK(f.Bus.Addresses.front() == 0x000000);
		CHECK(f.Bus.Addresses.back() == 0x01FFFE);

		// VRAM was written twice over; the second pass (source words 32768 onward) is what remains.
		for (uint32_t address : { 0x0000u, 0x1234u, 0xFFFEu })
		{
			const uint16_t expected = MockVdpBus::WordAt(0x10000 + address);
			CHECK(f.Video.GetVRAM()[address] == (expected >> 8));
			CHECK(f.Video.GetVRAM()[address + 1] == (expected & 0xFF));
		}
	}

	TEST_CASE("The 68000 DMA source wraps inside its 128 KB window")
	{
		VdpFixture f;
		SetupDma(f, 4, 0x05FFFC, 0x00);
		f.Command(c_DmaVram, 0x2000);
		REQUIRE(f.Bus.Addresses.size() == 4);
		CHECK(f.Bus.Addresses[0] == 0x05FFFC);
		CHECK(f.Bus.Addresses[1] == 0x05FFFE);
		CHECK(f.Bus.Addresses[2] == 0x040000);
		CHECK(f.Bus.Addresses[3] == 0x040002);
		// The source registers hold the wrapped address; the window (register 23) is unchanged.
		CHECK(f.Video.GetRegister(21) == 0x02);
		CHECK(f.Video.GetRegister(22) == 0x00);
		CHECK(f.Video.GetRegister(23) == 0x02);
	}

	TEST_CASE("A 68000 DMA without a bus reads open bus instead of crashing")
	{
		VdpFixture f;
		f.Video.SetBus(nullptr);
		SetupDma(f, 2, 0x000000, 0x00);
		f.Command(c_DmaVram, 0x2000);
		CHECK(f.Video.GetVRAM()[0x2000] == 0xFF);
		CHECK(f.Video.GetVRAM()[0x2003] == 0xFF);
	}

	TEST_CASE("A VRAM fill waits for the data write and then repeats its high byte")
	{
		VdpFixture f;
		f.Reg(15, 1);
		SetupDma(f, 0x10, 0, 0x80);
		f.Command(c_DmaVram, 0x3000);

		// Armed: nothing written yet, DMA reads busy.
		CHECK(f.Video.GetVRAM()[0x3000] == 0);
		CHECK((f.Video.ReadStatus() & 0x0002) == 0x0002);

		f.Video.WriteData(0xABCD);
		// The data write itself stores AB at $3000 and CD at $3001; the fill then writes AB to the 16
		// bytes from $3001.
		for (uint32_t address = 0x3000; address <= 0x3010; address++)
			CHECK(f.Video.GetVRAM()[address] == 0xAB);
		CHECK(f.Video.GetVRAM()[0x3011] == 0);
		CHECK(f.Video.GetVRAM()[0x2FFF] == 0);

		CHECK((f.Video.ReadStatus() & 0x0002) == 0);
		CHECK(f.Video.GetRegister(19) == 0);
		CHECK(f.Bus.Addresses.empty());

		// The fill is over: the next data write is an ordinary one.
		f.Video.WriteData(0x1200);
		CHECK(f.Video.GetVRAM()[0x3011] == 0x12);
		CHECK(f.Video.GetVRAM()[0x3012] == 0x00);
	}

	TEST_CASE("A VRAM fill from an odd address leaves the low byte of the data word below it")
	{
		VdpFixture f;
		f.Reg(15, 1);
		SetupDma(f, 4, 0, 0x80);
		f.Command(c_DmaVram, 0x3001);
		f.Video.WriteData(0xABCD);
		CHECK(f.Video.GetVRAM()[0x3000] == 0xCD);
		for (uint32_t address = 0x3001; address <= 0x3005; address++)
			CHECK(f.Video.GetVRAM()[address] == 0xAB);
		CHECK(f.Video.GetVRAM()[0x3006] == 0);
	}

	TEST_CASE("A VRAM fill with auto-increment 2 touches every other byte")
	{
		VdpFixture f;
		SetupDma(f, 3, 0, 0x80);
		f.Command(c_DmaVram, 0x3000);
		f.Video.WriteData(0xABCD);
		const uint8_t expected[] = { 0xAB, 0xCD, 0xAB, 0x00, 0xAB, 0x00, 0xAB, 0x00, 0x00 };
		for (uint32_t i = 0; i < 9; i++)
			CHECK(f.Video.GetVRAM()[0x3000 + i] == expected[i]);
	}

	TEST_CASE("A VRAM fill with length 0 writes 65536 bytes")
	{
		VdpFixture f;
		f.Reg(15, 1);
		SetupDma(f, 0, 0, 0x80);
		f.Command(c_DmaVram, 0x0000);
		f.Video.WriteData(0x5A00);
		for (uint32_t address = 0; address < 0x10000; address++)
			REQUIRE(f.Video.GetVRAM()[address] == 0x5A);
	}

	TEST_CASE("A new command cancels an armed VRAM fill")
	{
		VdpFixture f;
		f.Reg(15, 1);
		SetupDma(f, 0x10, 0, 0x80);
		f.Command(c_DmaVram, 0x3000);
		f.SetVramWrite(0x3800);
		CHECK((f.Video.ReadStatus() & 0x0002) == 0);
		f.Video.WriteData(0xABCD);
		CHECK(f.Video.GetVRAM()[0x3800] == 0xAB);
		CHECK(f.Video.GetVRAM()[0x3801] == 0xCD);
		CHECK(f.Video.GetVRAM()[0x3802] == 0x00);
		CHECK(f.Video.GetVRAM()[0x3000] == 0x00);
	}

	TEST_CASE("A VRAM copy duplicates bytes inside VRAM")
	{
		VdpFixture f;
		f.VramWords(0x1000, { 0x0102, 0x0304, 0x0506, 0x0708 });
		f.Reg(15, 1);
		SetupDma(f, 8, 0x1000, 0xC0);
		f.Command(c_DmaCopy, 0x2000);
		for (uint32_t i = 0; i < 8; i++)
			CHECK(f.Video.GetVRAM()[0x2000 + i] == i + 1);
		CHECK(f.Video.GetVRAM()[0x2008] == 0);
		CHECK(f.Bus.Addresses.empty());
		CHECK(f.Video.GetRegister(19) == 0);
		CHECK(f.Video.GetRegister(21) == 0x08);
		CHECK(f.Video.GetRegister(22) == 0x10);
	}

	TEST_CASE("An overlapping VRAM copy repeats the bytes it has just written")
	{
		VdpFixture f;
		f.VramWords(0x1000, { 0x1122, 0x3344, 0x5566 });
		f.Reg(15, 1);
		SetupDma(f, 8, 0x1000, 0xC0);
		f.Command(c_DmaCopy, 0x1002);
		// Ascending byte order: the first word keeps being copied forward.
		const uint8_t expected[] = { 0x11, 0x22, 0x11, 0x22, 0x11, 0x22, 0x11, 0x22, 0x11, 0x22, 0x00 };
		for (uint32_t i = 0; i < 11; i++)
			CHECK(f.Video.GetVRAM()[0x1000 + i] == expected[i]);
	}

	TEST_CASE("A VRAM copy with length 0 copies 65536 bytes")
	{
		VdpFixture f;
		f.Video.WriteVRAM16(0x0000, 0xA1B2);
		f.Reg(15, 1);
		SetupDma(f, 0, 0x0000, 0xC0);
		f.Command(c_DmaCopy, 0x0002);
		// Copying the whole memory two bytes forward smears the first word over all of it.
		for (uint32_t address = 0; address < 0x10000; address += 2)
		{
			REQUIRE(f.Video.GetVRAM()[address] == 0xA1);
			REQUIRE(f.Video.GetVRAM()[address + 1] == 0xB2);
		}
	}

	TEST_CASE("Direct pokes mask and bounds-check like the ports do")
	{
		Vdp vdp;
		vdp.WriteCRAM(5, 0xFFFF);
		vdp.WriteCRAM(64, 0x0EEE);
		vdp.WriteVSRAM(7, 0xFFFF);
		vdp.WriteVSRAM(40, 0x07FF);
		vdp.WriteVRAM8(0x1FFFF, 0x12);
		vdp.WriteVRAM16(0xFFFF, 0x3456);
		vdp.SetRegister(23, 0x77);
		vdp.SetRegister(24, 0x77);
		CHECK(vdp.GetCRAM()[5] == 0x0EEE);
		CHECK(vdp.GetVSRAM()[7] == 0x07FF);
		CHECK(vdp.GetVRAM()[0xFFFF] == 0x34);
		CHECK(vdp.GetVRAM()[0x0000] == 0x56);
		CHECK(vdp.GetRegister(23) == 0x77);
		CHECK(vdp.GetVRAM().size() == 65536);
		CHECK(vdp.GetCRAM().size() == 64);
		CHECK(vdp.GetVSRAM().size() == 40);
	}

	TEST_CASE("Reset clears memories, registers and the command latch")
	{
		VdpFixture f;
		f.Video.WriteControl(0x4000);   // leave a command half written
		f.Video.Reset();
		CHECK(f.Video.GetRegister(1) == 0);
		CHECK(f.Video.GetCRAM()[5] == 0);
		CHECK(f.Video.GetVRAM()[0x20] == 0);
		CHECK(f.Video.GetLine() == 0);
		f.Video.WriteControl(0x8104);   // would be swallowed as a second word if the latch survived
		CHECK(f.Video.GetRegister(1) == 0x04);
	}
}
