// NHL '94 (the C port in this repository) as a hosted program: the engine's reference benchmark.
//
// The ROM is never part of the repository. Set SLAPSHOT_NHL94_ROM to the path of your own dump of
// the 1 MB US/Europe cartridge to run the tests that boot the game; without it they are reported
// as skipped.
#ifdef SS_HAS_NHL94

#include <doctest/doctest.h>

#include "TestUtils.h"

#include "NHL94Program.h"
#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/MegaDrive/HostedConsole.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <set>

using namespace Slapshot;
using namespace Slapshot::MegaDrive;

namespace {

	std::optional<std::vector<uint8_t>> LoadUserRom()
	{
		const char* path = std::getenv("SLAPSHOT_NHL94_ROM");
		if (!path || !*path)
			return std::nullopt;
		return FileSystem::ReadBinary(path);
	}

	uint64_t HashFrame(const Console& console)
	{
		std::vector<uint8_t> rgba;
		uint32_t width = 0, height = 0;
		console.CopyFramebuffer(rgba, width, height);
		uint64_t hash = 0xcbf29ce484222325ull;
		for (uint8_t byte : rgba)
			hash = (hash ^ byte) * 0x100000001b3ull;
		return hash;
	}

	size_t CountColors(const Console& console)
	{
		std::set<uint32_t> colors;
		const uint32_t* framebuffer = console.GetVdp().GetFramebuffer();
		for (uint32_t y = 0; y < console.GetVdp().GetDisplayHeight(); y++)
			for (uint32_t x = 0; x < console.GetVdp().GetDisplayWidth(); x++)
				colors.insert(framebuffer[y * Vdp::MaxWidth + x]);
		return colors.size();
	}

}

TEST_CASE("NHL '94 is linked in as a hosted program and rejects a wrong ROM")
{
	const SlapshotHostedProgram* program = SlapshotNHL94Program();
	REQUIRE(program);
	CHECK(std::string(program->Name) == "nhl94");
	CHECK(program->RomSize == 0x100000);

	HostedProgramRegistry::Register(program);
	CHECK(HostedProgramRegistry::Find("nhl94") == program);

	Tests::QuietLog quiet;
	HostedConsole wrongSize(*program, std::vector<uint8_t>(1024, 0), VideoStandard::NTSC);
	CHECK(wrongSize.HasFailed());
	CHECK(wrongSize.GetError().find("1048576-byte") != std::string::npos);

	// Right size, wrong contents (a blank 1 MB image).
	HostedConsole wrongDump(*program, std::vector<uint8_t>(0x100000, 0xFF), VideoStandard::NTSC);
	CHECK(wrongDump.HasFailed());
	CHECK(wrongDump.GetError().find("7b1489ab501258133bf03e5f0892b77d04312580") != std::string::npos);
	wrongDump.RunFrame();
	CHECK(wrongDump.GetFrameCount() == 0);
}

TEST_CASE("NHL '94 boots, draws, plays sound and answers the pads (needs SLAPSHOT_NHL94_ROM)")
{
	auto rom = LoadUserRom();
	if (!rom)
	{
		MESSAGE("SLAPSHOT_NHL94_ROM is not set: skipping the NHL '94 boot test");
		return;
	}

	const SlapshotHostedProgram* program = SlapshotNHL94Program();
	REQUIRE_MESSAGE(HostedConsole::ValidateRom(*program, *rom).empty(), HostedConsole::ValidateRom(*program, *rom));

	HostedConsole console(*program, std::move(*rom), VideoStandard::NTSC);
	REQUIRE_FALSE(console.HasFailed());
	Ref<AudioStreamBuffer> audio = CreateRef<AudioStreamBuffer>(48000 * 30);
	console.GetSound().SetOutput(audio);

	std::set<uint64_t> distinctFrames;
	double peak = 0.0;
	std::vector<float> samples;
	auto start = std::chrono::steady_clock::now();

	// 30 seconds of the attract mode and menus, with Start pressed now and then.
	const int frames = 30 * 60;
	for (int frame = 0; frame < frames && !console.HasFailed(); frame++)
	{
		bool press = frame % 240 >= 200 && frame % 240 < 206;
		console.GetControllers().SetButtons(0, press ? PadButton::Start : 0);
		console.RunFrame();
		if (frame % 30 == 0)
			distinctFrames.insert(HashFrame(console));

		samples.resize(static_cast<size_t>(audio->GetAvailable()) * 2);
		audio->Read(samples.data(), audio->GetAvailable());
		for (float sample : samples)
			peak = std::max(peak, static_cast<double>(std::abs(sample)));
	}
	double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

	REQUIRE_MESSAGE(!console.HasFailed(), console.GetError());
	CHECK(console.GetFrameCount() == frames);
	// The display is on and shows pictures, and they change.
	CHECK((console.GetVdp().GetRegister(1) & 0x40) != 0);
	CHECK(CountColors(console) > 4);
	CHECK(distinctFrames.size() > 10);
	// The music plays.
	CHECK(peak > 0.05);
	// Full speed: 60 frames a second with plenty of room to spare.
	MESSAGE("NHL '94 ran " << frames << " frames in " << seconds << " s (" << frames / seconds << " frames/s)");
	CHECK(frames / seconds > 120.0);
}

TEST_CASE("NHL '94 runs deterministically: the same input gives the same frames (needs SLAPSHOT_NHL94_ROM)")
{
	auto rom = LoadUserRom();
	if (!rom)
	{
		MESSAGE("SLAPSHOT_NHL94_ROM is not set: skipping the NHL '94 determinism test");
		return;
	}

	const SlapshotHostedProgram* program = SlapshotNHL94Program();
	auto run = [&](std::vector<uint8_t> image)
	{
		HostedConsole console(*program, std::move(image), VideoStandard::NTSC);
		std::vector<uint64_t> hashes;
		for (int frame = 0; frame < 900; frame++)
		{
			console.GetControllers().SetButtons(0, (frame / 7) % 5 == 0 ? PadButton::Start | PadButton::C : 0);
			console.RunFrame();
			if (frame % 15 == 0)
				hashes.push_back(HashFrame(console));
		}
		return hashes;
	};

	CHECK(run(*rom) == run(*rom));
}

#endif
