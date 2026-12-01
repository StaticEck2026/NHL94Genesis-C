#include "VdpTestFixture.h"

#include <doctest/doctest.h>

#include <vector>

using namespace Slapshot::MegaDrive;
using namespace Slapshot::MegaDrive::VdpTest;

namespace {
	constexpr uint16_t c_StatusVInt = 0x0080;
	constexpr uint16_t c_StatusOddFrame = 0x0010;
	constexpr uint16_t c_StatusVBlank = 0x0008;
	constexpr uint16_t c_StatusHBlank = 0x0004;

	// Runs frames and returns the lines at whose EnterHBlank a horizontal interrupt became pending.
	// Every interrupt is acknowledged at once.
	std::vector<uint32_t> CollectHIntLines(VdpFixture& f, uint32_t frames)
	{
		std::vector<uint32_t> lines;
		const uint32_t total = frames * f.Video.GetLinesPerFrame();
		for (uint32_t i = 0; i < total; i++)
		{
			f.Video.BeginLine();
			CHECK(f.Video.GetInterruptLevel() != 4);
			f.Video.EnterHBlank();
			if (f.Video.GetInterruptLevel() == 4)
			{
				lines.push_back(f.Video.GetLine());
				f.Video.AcknowledgeInterrupt(4);
			}
			f.Video.EndLine();
		}
		return lines;
	}

	// Checks VBlank and the vertical interrupt over one frame for the fixture's current video mode.
	void CheckVBlankTiming(VdpFixture& f, uint32_t expectedLines, uint32_t expectedHeight)
	{
		REQUIRE(f.Video.GetLinesPerFrame() == expectedLines);
		REQUIRE(f.Video.GetDisplayHeight() == expectedHeight);
		REQUIRE(f.Video.GetLine() == 0);

		for (uint32_t line = 0; line < expectedLines; line++)
		{
			CAPTURE(line);
			REQUIRE(f.Video.GetLine() == line);
			f.Video.BeginLine();
			const uint16_t status = f.Video.ReadStatus();
			CHECK(((status & c_StatusVBlank) != 0) == (line >= expectedHeight));
			CHECK(((status & c_StatusVInt) != 0) == (line >= expectedHeight));
			CHECK(f.Video.IsZ80InterruptAsserted() == (line == expectedHeight));
			f.Video.EnterHBlank();
			f.Video.EndLine();
			CHECK(!f.Video.IsZ80InterruptAsserted());
		}

		// Back at the top: VBlank is over, the unacknowledged interrupt is still pending.
		CHECK(f.Video.GetLine() == 0);
		const uint16_t status = f.Video.ReadStatus();
		CHECK((status & c_StatusVBlank) == 0);
		CHECK((status & c_StatusVInt) != 0);
	}

	uint32_t HCounterAt(VdpFixture& f, uint32_t masterClocks)
	{
		f.Video.SetLineProgress(masterClocks);
		return f.Video.ReadHVCounter() & 0xFF;
	}

	uint32_t VCounterAtLine(VdpFixture& f, uint32_t line)
	{
		while (f.Video.GetLine() != line)
			f.RunLine();
		f.Video.BeginLine();
		return f.Video.ReadHVCounter() >> 8;
	}
}

TEST_SUITE("Vdp timing")
{
	TEST_CASE("An NTSC V28 frame has 262 lines with VBlank and the vertical interrupt from line 224")
	{
		VdpFixture f;
		CheckVBlankTiming(f, 262, 224);
	}

	TEST_CASE("A PAL V28 frame has 313 lines with VBlank and the vertical interrupt from line 224")
	{
		VdpFixture f;
		f.Video.SetVideoStandard(VideoStandard::PAL);
		CheckVBlankTiming(f, 313, 224);
	}

	TEST_CASE("A PAL V30 frame has 313 lines with VBlank and the vertical interrupt from line 240")
	{
		VdpFixture f;
		f.Video.SetVideoStandard(VideoStandard::PAL);
		f.Reg(1, 0x4C);
		CheckVBlankTiming(f, 313, 240);
	}

	TEST_CASE("An NTSC V30 frame has 262 lines with VBlank and the vertical interrupt from line 240")
	{
		VdpFixture f;
		f.Reg(1, 0x4C);
		CheckVBlankTiming(f, 262, 240);
	}

	TEST_CASE("The VBlank status bit reads set while the display is disabled")
	{
		VdpFixture f;
		f.Reg(1, 0x04);
		f.Video.BeginLine();
		CHECK((f.Video.ReadStatus() & c_StatusVBlank) != 0);
		f.Reg(1, 0x44);
		CHECK((f.Video.ReadStatus() & c_StatusVBlank) == 0);
	}

	TEST_CASE("The vertical interrupt reaches the 68000 only while enabled in register 1")
	{
		VdpFixture f;
		f.RunLines(224);
		f.Video.BeginLine();
		CHECK(f.Video.IsVerticalInterruptPending());
		CHECK(f.Video.GetInterruptLevel() == 0);

		// Enabling it later delivers the interrupt that is still pending.
		f.Reg(1, 0x64);
		CHECK(f.Video.GetInterruptLevel() == 6);
		f.Reg(1, 0x44);
		CHECK(f.Video.GetInterruptLevel() == 0);
	}

	TEST_CASE("Acknowledging level 6 clears the vertical interrupt and nothing else")
	{
		VdpFixture f;
		f.Reg(0, 0x14);
		f.Reg(1, 0x64);
		f.Reg(10, 0);
		f.Video.BeginLine();
		f.Video.EnterHBlank();          // horizontal interrupt pending from line 0
		f.Video.EndLine();
		f.RunLines(223);
		f.Video.BeginLine();            // line 224: vertical interrupt pending as well

		CHECK(f.Video.GetInterruptLevel() == 6);
		f.Video.AcknowledgeInterrupt(4);
		CHECK(f.Video.GetInterruptLevel() == 6);
		CHECK(!f.Video.IsHorizontalInterruptPending());

		f.Video.EnterHBlank();          // VBlank line: no new horizontal interrupt
		CHECK(!f.Video.IsHorizontalInterruptPending());

		f.Video.AcknowledgeInterrupt(6);
		CHECK(f.Video.GetInterruptLevel() == 0);
		CHECK((f.Video.ReadStatus() & c_StatusVInt) == 0);
	}

	TEST_CASE("With both interrupts pending the vertical one is delivered first")
	{
		VdpFixture f;
		f.Reg(0, 0x14);
		f.Reg(1, 0x64);
		f.Reg(10, 0);
		f.RunLines(224);
		f.Video.BeginLine();
		CHECK(f.Video.GetInterruptLevel() == 6);
		f.Video.AcknowledgeInterrupt(6);
		CHECK(f.Video.GetInterruptLevel() == 4);
		f.Video.AcknowledgeInterrupt(4);
		CHECK(f.Video.GetInterruptLevel() == 0);
	}

	TEST_CASE("Acknowledging an unknown level changes nothing")
	{
		VdpFixture f;
		f.Reg(1, 0x64);
		f.RunLines(224);
		f.Video.BeginLine();
		for (uint8_t level : { uint8_t{ 0 }, uint8_t{ 1 }, uint8_t{ 2 }, uint8_t{ 3 }, uint8_t{ 5 }, uint8_t{ 7 } })
			f.Video.AcknowledgeInterrupt(level);
		CHECK(f.Video.GetInterruptLevel() == 6);
	}

	TEST_CASE("The horizontal interrupt fires every register 10 + 1 lines, starting at line register 10")
	{
		for (uint32_t reload : { 0u, 1u, 2u, 5u, 7u, 100u, 111u, 222u, 223u, 224u, 255u })
		{
			CAPTURE(reload);
			VdpFixture f;
			f.Reg(0, 0x14);
			f.Reg(10, reload);

			std::vector<uint32_t> expected;
			for (uint32_t frame = 0; frame < 2; frame++)
			{
				for (uint32_t line = reload; line < 224; line += reload + 1)
					expected.push_back(line);
			}
			CHECK(CollectHIntLines(f, 2) == expected);
		}
	}

	TEST_CASE("The horizontal interrupt follows the V30 display height")
	{
		VdpFixture f;
		f.Video.SetVideoStandard(VideoStandard::PAL);
		f.Reg(0, 0x14);
		f.Reg(1, 0x4C);
		f.Reg(10, 79);
		CHECK(CollectHIntLines(f, 1) == std::vector<uint32_t>{ 79, 159, 239 });
	}

	TEST_CASE("The horizontal interrupt reaches the 68000 only while enabled in register 0")
	{
		VdpFixture f;
		f.Reg(10, 0);
		f.Video.BeginLine();
		f.Video.EnterHBlank();
		CHECK(f.Video.IsHorizontalInterruptPending());
		CHECK(f.Video.GetInterruptLevel() == 0);
		f.Reg(0, 0x14);
		CHECK(f.Video.GetInterruptLevel() == 4);
		f.Video.AcknowledgeInterrupt(4);
		CHECK(f.Video.GetInterruptLevel() == 0);
		CHECK(!f.Video.IsHorizontalInterruptPending());
	}

	TEST_CASE("A new register 10 value is used from the next counter reload")
	{
		VdpFixture f;
		f.Reg(0, 0x14);
		f.Reg(10, 10);

		std::vector<uint32_t> lines;
		for (uint32_t line = 0; line < 262; line++)
		{
			f.Video.BeginLine();
			if (line == 3)
				f.Reg(10, 2);
			f.Video.EnterHBlank();
			if (f.Video.GetInterruptLevel() == 4)
			{
				lines.push_back(line);
				f.Video.AcknowledgeInterrupt(4);
			}
			f.Video.EndLine();
		}

		// The count of 10 loaded at line 0 runs out at line 10; from then on the period is 3 lines.
		std::vector<uint32_t> expected;
		for (uint32_t line = 10; line < 224; line += 3)
			expected.push_back(line);
		CHECK(lines == expected);
	}

	TEST_CASE("The odd frame flag stays clear without interlace and alternates with it")
	{
		VdpFixture f;
		for (uint32_t frame = 0; frame < 3; frame++)
		{
			CHECK((f.Video.ReadStatus() & c_StatusOddFrame) == 0);
			f.RunFrame();
		}

		for (uint32_t interlace : { 0x83u, 0x87u })
		{
			CAPTURE(interlace);
			VdpFixture g;
			g.Reg(12, interlace);
			bool expected = false;
			for (uint32_t frame = 0; frame < 5; frame++)
			{
				CHECK(((g.Video.ReadStatus() & c_StatusOddFrame) != 0) == expected);
				CHECK(g.Video.IsOddFrame() == expected);
				g.RunFrame();
				expected = !expected;
			}

			// Leaving interlace clears the flag at the next frame.
			g.Reg(12, 0x81);
			g.RunFrame();
			CHECK(!g.Video.IsOddFrame());
		}
	}

	TEST_CASE("The H counter in H32 counts 00-93 and then E9-FF")
	{
		VdpFixture f(false);
		f.Video.BeginLine();
		// Ten master clocks per pixel, two pixels per count.
		CHECK(HCounterAt(f, 0) == 0x00);
		CHECK(HCounterAt(f, 19) == 0x00);
		CHECK(HCounterAt(f, 20) == 0x01);
		CHECK(HCounterAt(f, 2560) == 0x80);
		CHECK(HCounterAt(f, 2959) == 0x93);
		CHECK(HCounterAt(f, 2960) == 0xE9);
		CHECK(HCounterAt(f, 2980) == 0xEA);
		CHECK(HCounterAt(f, 3419) == 0xFF);
		// Positions past the end of the line are clamped to its last clock.
		CHECK(HCounterAt(f, 100000) == 0xFF);
	}

	TEST_CASE("The H counter in H40 counts 00-B6 and then E4-FF")
	{
		VdpFixture f(true);
		f.Video.BeginLine();
		// 420 pixels spread over the 3420 master clocks of a line.
		CHECK(HCounterAt(f, 0) == 0x00);
		CHECK(HCounterAt(f, 1629) == 0x64);    // pixel 200
		CHECK(HCounterAt(f, 2964) == 0xB6);    // pixel 364, the last before the jump
		CHECK(HCounterAt(f, 2973) == 0xE4);    // pixel 365
		CHECK(HCounterAt(f, 3419) == 0xFF);
	}

	TEST_CASE("The V counter steps after the end of active display, before the line ends")
	{
		VdpFixture f32(false);
		f32.RunLines(5);
		f32.Video.BeginLine();
		f32.Video.SetLineProgress(2659);     // pixel 265
		CHECK((f32.Video.ReadHVCounter() >> 8) == 5);
		f32.Video.SetLineProgress(2660);     // pixel 266 = H counter $10A
		CHECK((f32.Video.ReadHVCounter() >> 8) == 6);

		VdpFixture f40(true);
		f40.RunLines(5);
		f40.Video.BeginLine();
		f40.Video.SetLineProgress(2686);     // pixel 329
		CHECK((f40.Video.ReadHVCounter() >> 8) == 5);
		f40.Video.SetLineProgress(2688);     // pixel 330 = H counter $14A
		CHECK((f40.Video.ReadHVCounter() >> 8) == 6);
	}

	TEST_CASE("The V counter wraps to 0 on the last line of the frame")
	{
		VdpFixture f;
		CHECK(VCounterAtLine(f, 261) == 0xFF);
		f.Video.SetLineProgress(3400);
		CHECK((f.Video.ReadHVCounter() >> 8) == 0x00);
	}

	TEST_CASE("The NTSC V counter counts 00-EA and then E5-FF")
	{
		VdpFixture f;
		CHECK(VCounterAtLine(f, 0) == 0x00);
		f.Video.EndLine();
		CHECK(VCounterAtLine(f, 0x80) == 0x80);
		f.Video.EndLine();
		CHECK(VCounterAtLine(f, 0xEA) == 0xEA);
		f.Video.EndLine();
		CHECK(VCounterAtLine(f, 0xEB) == 0xE5);
		f.Video.EndLine();
		CHECK(VCounterAtLine(f, 261) == 0xFF);
	}

	TEST_CASE("The PAL V28 V counter counts 00-FF, 00-02 and then CA-FF")
	{
		VdpFixture f;
		f.Video.SetVideoStandard(VideoStandard::PAL);
		CHECK(VCounterAtLine(f, 0xFF) == 0xFF);
		f.Video.EndLine();
		CHECK(VCounterAtLine(f, 0x100) == 0x00);
		f.Video.EndLine();
		CHECK(VCounterAtLine(f, 0x102) == 0x02);
		f.Video.EndLine();
		CHECK(VCounterAtLine(f, 0x103) == 0xCA);
		f.Video.EndLine();
		CHECK(VCounterAtLine(f, 312) == 0xFF);
	}

	TEST_CASE("The PAL V30 V counter counts 00-FF, 00-0A and then D2-FF")
	{
		VdpFixture f;
		f.Video.SetVideoStandard(VideoStandard::PAL);
		f.Reg(1, 0x4C);
		CHECK(VCounterAtLine(f, 0x10A) == 0x0A);
		f.Video.EndLine();
		CHECK(VCounterAtLine(f, 0x10B) == 0xD2);
		f.Video.EndLine();
		CHECK(VCounterAtLine(f, 312) == 0xFF);
	}

	TEST_CASE("Interlaced modes rearrange the V counter bits")
	{
		// Mode 1: bit 0 is replaced by bit 8 of the line counter.
		VdpFixture f1;
		f1.Reg(12, 0x83);
		CHECK(VCounterAtLine(f1, 5) == 0x04);

		// Mode 2: the counter is shifted left and bit 0 takes the old bit 7.
		VdpFixture f2;
		f2.Reg(12, 0x87);
		CHECK(VCounterAtLine(f2, 5) == 0x0A);
		f2.Video.EndLine();
		CHECK(VCounterAtLine(f2, 0x85) == 0x0B);
	}

	TEST_CASE("Register 0 bit 1 freezes the HV counter")
	{
		VdpFixture f(false);
		f.RunLines(7);
		f.Video.BeginLine();
		f.Video.SetLineProgress(400);
		CHECK(f.Video.ReadHVCounter() == 0x0714);
		f.Reg(0, 0x06);

		f.Video.SetLineProgress(1000);
		CHECK(f.Video.ReadHVCounter() == 0x0714);
		f.Video.EnterHBlank();
		f.Video.EndLine();
		f.RunLines(3);
		CHECK(f.Video.ReadHVCounter() == 0x0714);

		f.Reg(0, 0x04);
		CHECK(f.Video.ReadHVCounter() == 0x0B00);
	}

	TEST_CASE("The HBlank status bit is set at the ends of the line and clear in the middle")
	{
		VdpFixture f40(true);
		f40.Video.BeginLine();
		CHECK((f40.Video.ReadStatus() & c_StatusHBlank) != 0);     // H counter 00, before 06
		f40.Video.SetLineProgress(200);
		CHECK((f40.Video.ReadStatus() & c_StatusHBlank) == 0);
		f40.Video.SetLineProgress(2600);
		CHECK((f40.Video.ReadStatus() & c_StatusHBlank) == 0);
		f40.Video.SetLineProgress(2940);                           // H counter B4
		CHECK((f40.Video.ReadStatus() & c_StatusHBlank) != 0);
		f40.Video.SetLineProgress(3400);
		CHECK((f40.Video.ReadStatus() & c_StatusHBlank) != 0);

		VdpFixture f32(false);
		f32.Video.BeginLine();
		CHECK((f32.Video.ReadStatus() & c_StatusHBlank) != 0);     // H counter 00, before 05
		f32.Video.SetLineProgress(100);                            // H counter 05
		CHECK((f32.Video.ReadStatus() & c_StatusHBlank) == 0);
		f32.Video.SetLineProgress(2939);                           // H counter 92
		CHECK((f32.Video.ReadStatus() & c_StatusHBlank) == 0);
		f32.Video.SetLineProgress(2940);                           // H counter 93
		CHECK((f32.Video.ReadStatus() & c_StatusHBlank) != 0);
	}

	TEST_CASE("Changing the video standard keeps the line counter inside the new frame")
	{
		VdpFixture f;
		f.Video.SetVideoStandard(VideoStandard::PAL);
		f.RunLines(300);
		CHECK(f.Video.GetLine() == 300);
		f.Video.SetVideoStandard(VideoStandard::NTSC);
		CHECK(f.Video.GetLine() < 262);
		f.RunFrame();
		CHECK(f.Video.GetLine() == 0);
	}
}
