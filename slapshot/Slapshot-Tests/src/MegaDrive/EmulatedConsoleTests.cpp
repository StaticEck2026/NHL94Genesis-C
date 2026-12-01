#include <doctest/doctest.h>

#include "TestUtils.h"

#include "Slapshot/MegaDrive/EmulatedConsole.h"
#include "Slapshot/MegaDrive/Module.h"

#include <cmath>

using namespace Slapshot;
using namespace Slapshot::MegaDrive;

namespace {

	const std::filesystem::path c_DataDirectory = std::filesystem::path(SS_TEST_DATA_DIR) / "MegaDrive";

	// Builds the test cartridge (assembly + Z80 driver) with Slapshot's assemblers.
	Ref<EmulatedConsole> CreateTestConsole(Tests::TempDirectory& build, ModuleBuildResult* buildResult = nullptr)
	{
		std::string error;
		auto definition = ModuleDefinition::Load(c_DataDirectory / "TestRom.ssmd", error);
		REQUIRE_MESSAGE(definition, error);
		ModuleBuildResult result;
		Ref<Console> console = ModuleBuilder::CreateConsole(*definition, build.GetPath(), result, error);
		for (const std::string& message : result.Errors)
			MESSAGE(message);
		REQUIRE_MESSAGE(console, error);
		REQUIRE(console->GetKind() == ConsoleKind::Emulated);
		if (buildResult)
			*buildResult = result;
		return std::static_pointer_cast<EmulatedConsole>(console);
	}

	uint32_t PixelAt(const Console& console, uint32_t x, uint32_t y)
	{
		return console.GetVdp().GetFramebuffer()[y * Vdp::MaxWidth + x];
	}

	uint32_t FindSymbol(const ModuleBuildResult& build, const std::string& name)
	{
		for (const ModuleSymbol& symbol : build.Symbols)
		{
			if (symbol.Name == name)
				return symbol.Address;
		}
		FAIL("no symbol " << name);
		return 0;
	}

}

TEST_CASE("The test cartridge assembles and boots: interrupts, raster split, pads, Z80 and FM")
{
	Tests::TempDirectory build;
	ModuleBuildResult buildResult;
	Ref<EmulatedConsole> console = CreateTestConsole(build, &buildResult);
	CHECK(console->GetCartridgeName() == "SLAPSHOT TEST ROM");
	CHECK(FindSymbol(buildResult, "Start") == 0x200); // right after the 512-byte header
	REQUIRE(buildResult.Shared.size() == 3);

	Ref<AudioStreamBuffer> audio = CreateRef<AudioStreamBuffer>(48000 * 4);
	console->GetSound().SetOutput(audio);

	for (int frame = 0; frame < 10; frame++)
		console->RunFrame();
	REQUIRE_FALSE(console->HasFailed());
	CHECK(console->GetFrameCount() == 10);
	CHECK(console->GetLastStopReason() == StopReason::FrameComplete);

	// The vertical interrupt runs once a frame once interrupts are on. Before that the program
	// clears 64 KB of RAM with clr.l: 16,384 passes of about 22 cycles, nearly three frames.
	uint32_t frames = console->ReadWorkRam32(0x0000);
	CHECK(frames >= 6);
	CHECK(frames <= 8);
	console->RunFrame();
	CHECK(console->ReadWorkRam32(0x0000) == frames + 1);
	// The main loop ran many times between interrupts.
	CHECK(console->ReadWorkRam32(0x0008) > 1000);

	// H interrupts every line of the active display, and the split at line 100.
	CHECK(PixelAt(*console, 160, 50) == Vdp::ColorToRGBA(0x0E00));
	CHECK(PixelAt(*console, 160, 150) == Vdp::ColorToRGBA(0x000E));

	// The Z80 ran its program and set its flag; the 68000 copied it.
	CHECK(console->GetZ80Ram()[0x1000] == 0x5A);
	CHECK(console->ReadWorkRam(0x000E) == 0x5A);
	CHECK(console->IsZ80Running());

	// The YM2612 tone reached the output.
	std::vector<float> samples(static_cast<size_t>(audio->GetAvailable()) * 2);
	audio->Read(samples.data(), audio->GetAvailable());
	double sum = 0.0;
	for (size_t i = samples.size() / 2; i < samples.size(); i++)
		sum += static_cast<double>(samples[i]) * samples[i];
	CHECK(std::sqrt(sum / static_cast<double>(samples.size() / 2)) > 0.05);

	// Pad input reaches the program (six-button pad on port 1, read with TH low then high).
	console->GetControllers().SetButtons(0, PadButton::A | PadButton::Right);
	console->RunFrame();
	uint16_t pad = console->ReadWorkRam16(0x0004);
	CHECK((pad & 0x10) == 0);          // A pressed (TH low byte)
	CHECK(((pad >> 8) & 0x08) == 0);   // Right pressed (TH high byte)
	CHECK(((pad >> 8) & 0x04) != 0);   // Left not pressed

	// Save RAM from the cartridge header.
	CHECK(console->GetSaveRam().GetBaseAddress() == 0x200000);
}

TEST_CASE("Frames take the console's time and the 68000 runs at its clock")
{
	Tests::TempDirectory build;
	Ref<EmulatedConsole> console = CreateTestConsole(build);
	M68000State before = console->GetM68000State();
	console->RunFrame();
	M68000State after = console->GetM68000State();
	// One NTSC frame is 896,040 master clocks: 128,005.7 68000 cycles.
	double cycles = static_cast<double>(after.TotalCycles - before.TotalCycles);
	CHECK(cycles == doctest::Approx(896040.0 / 7.0).epsilon(0.001));
	CHECK(console->GetFrameTime() == 0);
}

TEST_CASE("Breakpoints stop the console mid-frame and running again resumes")
{
	Tests::TempDirectory build;
	ModuleBuildResult buildResult;
	Ref<EmulatedConsole> console = CreateTestConsole(build, &buildResult);
	uint32_t vint = FindSymbol(buildResult, "VInt");

	console->AddBreakpoint(vint);
	// The first interrupt comes once start-up has cleared RAM (about three frames).
	for (int frame = 0; frame < 6 && console->GetLastStopReason() != StopReason::Breakpoint; frame++)
		console->RunFrame();
	REQUIRE(console->GetLastStopReason() == StopReason::Breakpoint);
	CHECK(console->GetM68000State().PC == vint);
	uint64_t framesAtBreak = console->GetFrameCount();
	uint32_t timeAtBreak = console->GetFrameTime();
	CHECK(timeAtBreak > 0);

	// Stepping one instruction moves past the breakpoint.
	console->StepInstruction();
	CHECK(console->GetLastStopReason() == StopReason::Stepped);
	CHECK(console->GetM68000State().PC != vint);

	// Running again stops at the next frame's interrupt.
	console->RunFrame();
	CHECK(console->GetLastStopReason() == StopReason::FrameComplete);
	console->RunFrame();
	CHECK(console->GetLastStopReason() == StopReason::Breakpoint);
	CHECK(console->GetFrameCount() == framesAtBreak + 1);

	console->ClearBreakpoints();
	console->RunFrame();
	console->RunFrame();
	CHECK(console->GetLastStopReason() == StopReason::FrameComplete);
	CHECK(console->GetBreakpoints().empty());
}

TEST_CASE("Save states restore the machine exactly")
{
	Tests::TempDirectory build;
	Ref<EmulatedConsole> console = CreateTestConsole(build);
	for (int frame = 0; frame < 5; frame++)
		console->RunFrame();
	std::vector<uint8_t> state = console->SaveState();

	for (int frame = 0; frame < 5; frame++)
		console->RunFrame();
	uint32_t loops = console->ReadWorkRam32(0x0008);
	std::vector<uint32_t> picture(console->GetVdp().GetFramebuffer(), console->GetVdp().GetFramebuffer() + Vdp::MaxWidth * Vdp::MaxHeight);
	M68000State cpu = console->GetM68000State();

	REQUIRE(console->LoadState(state));
	for (int frame = 0; frame < 5; frame++)
		console->RunFrame();
	CHECK(console->ReadWorkRam32(0x0008) == loops);
	CHECK(console->GetM68000State() == cpu);
	CHECK(std::equal(picture.begin(), picture.end(), console->GetVdp().GetFramebuffer()));

	// Corrupt or foreign states are refused and leave the machine alone.
	CHECK_FALSE(console->LoadState({}));
	std::vector<uint8_t> truncated(state.begin(), state.begin() + static_cast<ptrdiff_t>(state.size() / 2));
	CHECK_FALSE(console->LoadState(truncated));
	std::vector<uint8_t> wrongMagic = state;
	wrongMagic[0] ^= 0xFF;
	CHECK_FALSE(console->LoadState(wrongMagic));
	CHECK(console->GetM68000State() == cpu);
}

TEST_CASE("The 68000's address space: RAM mirrors, ROM, peeks and pokes")
{
	Tests::TempDirectory build;
	Ref<EmulatedConsole> console = CreateTestConsole(build);
	console->RunFrame();

	CHECK(console->Peek16(4) == ((console->GetRom()[4] << 8) | console->GetRom()[5]));
	CHECK(console->Poke8(0xFF0100, 0x42));
	CHECK(console->ReadWorkRam(0x100) == 0x42);
	// Work RAM is mirrored across $E00000-$FFFFFF.
	CHECK(console->Peek8(0xE00100) == 0x42);
	CHECK(console->Poke8(0xA00010, 7));
	CHECK(console->GetZ80Ram()[0x10] == 7);
	CHECK_FALSE(console->Poke8(0x000100, 1));
	CHECK(console->Peek8(0xC00004) == 0xFF);
}

TEST_CASE("Bad cartridges fail cleanly")
{
	Tests::QuietLog quiet;
	EmulatedConsole tiny(std::vector<uint8_t>(16, 0), VideoStandard::NTSC);
	CHECK(tiny.HasFailed());
	tiny.RunFrame();
	CHECK(tiny.GetLastStopReason() == StopReason::Halted);

	EmulatedConsole huge(std::vector<uint8_t>(EmulatedConsole::MaxRomSize + 2, 0), VideoStandard::NTSC);
	CHECK(huge.HasFailed());

	// An odd program counter and an odd stack: the address error cannot be stacked, so the
	// 68000 double-faults and halts.
	std::vector<uint8_t> rom(0x400, 0xFF);
	rom[0] = 0x00; rom[1] = 0xFF; rom[2] = 0xFE; rom[3] = 0x01;
	rom[4] = 0x00; rom[5] = 0x00; rom[6] = 0x02; rom[7] = 0x01;
	EmulatedConsole broken(rom, VideoStandard::PAL);
	REQUIRE_FALSE(broken.HasFailed());
	broken.RunFrame();
	CHECK(broken.HasFailed());
	CHECK(broken.GetLastStopReason() == StopReason::Halted);
	CHECK(broken.GetTiming().LinesPerFrame == 313);
}
