#include <doctest/doctest.h>

#include "Slapshot/MegaDrive/ControllerPorts.h"
#include "Slapshot/MegaDrive/SaveRam.h"

#include "TestUtils.h"

using namespace Slapshot;
using namespace Slapshot::MegaDrive;

namespace {

	constexpr uint32_t Data1 = 0xA10003, Data2 = 0xA10005, Control1 = 0xA10009, Control2 = 0xA1000B;

	// Reads a 3-button pad the way games do: TH low, then TH high.
	std::pair<uint8_t, uint8_t> ReadThreeButton(ControllerPorts& ports, uint32_t data)
	{
		ports.Write(data, 0x00);
		uint8_t low = ports.Read(data);
		ports.Write(data, 0x40);
		uint8_t high = ports.Read(data);
		return { low, high };
	}

}

TEST_CASE("The version register reports region and hardware version")
{
	ControllerPorts ports;
	CHECK(ports.Read(0xA10001) == 0xA1);
	ports.SetRegion(false, true);
	CHECK(ports.Read(0xA10001) == 0x61);
	// Even addresses mirror the odd registers.
	CHECK(ports.Read(0xA10000) == ports.Read(0xA10001));
	ports.Write(0xA10001, 0x00);
	CHECK(ports.Read(0xA10001) == 0x61);
}

TEST_CASE("A 3-button pad reports its buttons active low in two halves selected by TH")
{
	ControllerPorts ports;
	ports.Write(Control1, 0x40);

	auto [idleLow, idleHigh] = ReadThreeButton(ports, Data1);
	CHECK(idleLow == 0x33);  // Up/Down high, bits 2-3 low, A/Start high
	CHECK(idleHigh == 0x7F);

	ports.SetButtons(0, PadButton::Up | PadButton::Right | PadButton::A | PadButton::C | PadButton::Start);
	auto [low, high] = ReadThreeButton(ports, Data1);
	CHECK(low == 0x02);   // Up pressed, A and Start pressed
	CHECK(high == 0x56);  // Up, Right, C pressed; TH reads back high

	// Player 2 is on port 2 and does not see player 1's buttons.
	ports.Write(Control2, 0x40);
	ports.SetButtons(1, PadButton::B);
	auto [low2, high2] = ReadThreeButton(ports, Data2);
	CHECK(low2 == 0x33);
	CHECK(high2 == 0x6F);

	// The game's own reading code (src/sound.c: ReadPad3Button) gives active-low bits:
	// buttons in bits 4-7 (B, C, A, Start), directions in bits 0-3.
	uint8_t combined = static_cast<uint8_t>(((low << 2) & 0xC0) | (high & 0x3F));
	CHECK(combined == 0x16);
}

TEST_CASE("Data lines set as outputs read back the latch")
{
	ControllerPorts ports;
	ports.Write(Control1, 0x7F);
	ports.Write(Data1, 0x15);
	CHECK(ports.Read(Data1) == 0x15);
	CHECK(ports.Read(Control1) == 0x7F);
	ports.Write(Data1, 0x95);
	CHECK(ports.Read(Data1) == 0x95);
}

TEST_CASE("An empty port floats high")
{
	ControllerPorts ports;
	ports.SetDevice(1, PortDevice::None);
	ports.Write(Control2, 0x40);
	CHECK((ReadThreeButton(ports, Data2).second & 0x3F) == 0x3F);
}

TEST_CASE("A 6-button pad identifies itself and reports X, Y, Z and Mode")
{
	ControllerPorts ports;
	ports.SetDevice(0, PortDevice::SixButton);
	// Latch TH high before making it an output, as games do: making it an output while the latch
	// is low would itself be a TH transition the pad counts.
	ports.Write(Data1, 0x40);
	ports.Write(Control1, 0x40);
	ports.SetButtons(0, PadButton::X | PadButton::Z | PadButton::B);

	// Phases: TH high, low, high, low, high, low (ID), high (XYZ), low.
	uint8_t reads[8];
	for (int i = 0; i < 8; i++)
	{
		ports.Write(Data1, (i % 2 == 0) ? 0x40 : 0x00);
		reads[i] = ports.Read(Data1);
	}
	CHECK((reads[5] & 0x0F) == 0x00);
	CHECK((reads[6] & 0x0F) == 0x0A); // Z (bit 0) and X (bit 2) pressed
	CHECK((reads[6] & 0x10) == 0x00); // B pressed
	CHECK((reads[7] & 0x0F) == 0x0F);
	// The first halves look like a 3-button pad.
	CHECK((reads[1] & 0x0C) == 0x00);

	// After a pause the sequence starts again.
	ports.OnFrame();
	ports.Write(Data1, 0x00);
	CHECK((ports.Read(Data1) & 0x0C) == 0x00);
	ports.Write(Data1, 0x40);
	CHECK((ports.Read(Data1) & 0x0F) == 0x0F);

	SUBCASE("a 3-button game that reads TH low then high every frame never sees the extra buttons")
	{
		ports.SetButtons(0, PadButton::Mode);
		for (int frame = 0; frame < 10; frame++)
		{
			auto [low, high] = ReadThreeButton(ports, Data1);
			CHECK((high & 0x0F) == 0x0F);
			CHECK((low & 0x0C) == 0x00);
			ports.OnFrame();
		}
	}
}

TEST_CASE("EA's 4 Way Play is detected as the game detects it and selects four pads")
{
	ControllerPorts ports;

	// The game's detection (src/fourway.c: Detect4WayPlay) without the adaptor fails...
	auto detect = [&]
	{
		ports.Write(0xA10009, 0x40);
		ports.Write(0xA1000B, 0x43);
		ports.Write(0xA10005, 0x7C);
		ports.Write(0xA1000B, 0x7F);
		ports.Write(0xA10005, 0x7C);
		return (ports.Read(0xA10003) & 3) == 0;
	};
	CHECK_FALSE(detect());

	// ...and with it succeeds.
	ports.Reset();
	ports.SetDevice(0, PortDevice::EA4WayPlay);
	CHECK(ports.GetDevice(1) == PortDevice::None);
	CHECK(detect());

	for (uint32_t player = 0; player < 4; player++)
		ports.SetButtons(player, static_cast<uint16_t>(PadButton::Up << player));

	for (uint32_t player = 0; player < 4; player++)
	{
		ports.Write(Data2, static_cast<uint8_t>(0x0C | player << 4));
		auto [low, high] = ReadThreeButton(ports, Data1);
		CHECK((high & 0x0F) == static_cast<uint8_t>(0x0F & ~(1u << player)));
		(void)low;
	}

	// Removing the adaptor gives port 2 its pad back.
	ports.SetDevice(0, PortDevice::ThreeButton);
	CHECK(ports.GetDevice(1) == PortDevice::ThreeButton);
	// The adaptor only fits port 1.
	ports.SetDevice(1, PortDevice::EA4WayPlay);
	CHECK(ports.GetDevice(1) == PortDevice::ThreeButton);
}

TEST_CASE("Controller state survives a save and rejects malformed data")
{
	ControllerPorts ports;
	ports.SetDevice(0, PortDevice::SixButton);
	ports.Write(Control1, 0x40);
	ports.Write(Data1, 0x00);
	std::vector<uint8_t> saved = ports.Serialize();

	ControllerPorts restored;
	REQUIRE(restored.Deserialize(saved));
	CHECK(restored.Serialize() == saved);
	CHECK(restored.GetDevice(0) == PortDevice::SixButton);

	CHECK_FALSE(restored.Deserialize({}));
	std::vector<uint8_t> bad = saved;
	bad[0] = 99;
	CHECK_FALSE(restored.Deserialize(bad));
	CHECK(restored.Serialize() == saved);
}

TEST_CASE("Out-of-range players and ports are ignored")
{
	ControllerPorts ports;
	ports.SetButtons(9, PadButton::A);
	CHECK(ports.GetButtons(9) == 0);
	ports.SetDevice(7, PortDevice::SixButton);
	CHECK(ports.GetDevice(7) == PortDevice::None);
	// Serial registers exist but no serial device is attached.
	CHECK(ports.Read(0xA1000F) == 0xFF);
	ports.Write(0xA10013, 0xFF);
	CHECK(ports.Read(0xA10013) == 0xF8);
}

TEST_CASE("Save RAM maps one byte lane, persists and tracks changes")
{
	SaveRam ram(0x200000, 0x2000, SaveRam::Lanes::OddBytes);
	CHECK(ram.GetWindowSize() == 0x4000);
	CHECK(ram.Contains(0x200001));
	CHECK(ram.Contains(0x203FFF));
	CHECK_FALSE(ram.Contains(0x204000));
	CHECK_FALSE(ram.Contains(0x1FFFFF));

	CHECK(ram.Read8(1) == 0xFF);
	CHECK_FALSE(ram.IsDirty());
	ram.Write8(1, 0x12);
	ram.Write8(0, 0x34); // the even lane is not connected
	CHECK(ram.Read8(1) == 0x12);
	CHECK(ram.Read8(0) == 0xFF);
	CHECK(ram.GetData()[0] == 0x12);
	CHECK(ram.IsDirty());
	ram.Write8(0x9999999, 1);

	Tests::TempDirectory directory;
	REQUIRE(ram.SaveToFile(directory / "game.srm"));
	CHECK_FALSE(ram.IsDirty());

	SaveRam loaded;
	REQUIRE(loaded.LoadFromFile(directory / "game.srm"));
	CHECK(loaded.Read8(1) == 0x12);
	CHECK_FALSE(loaded.LoadFromFile(directory / "missing.srm"));

	SaveRam both(0x200000, 4, SaveRam::Lanes::Both);
	both.Write8(2, 7);
	CHECK(both.Read8(2) == 7);
	both.Clear();
	CHECK(both.Read8(2) == 0xFF);
}
