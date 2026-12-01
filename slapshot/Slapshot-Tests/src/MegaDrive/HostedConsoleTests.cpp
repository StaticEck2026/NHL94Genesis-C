#include <doctest/doctest.h>

#include "TestUtils.h"

#include "Slapshot/MegaDrive/HostedConsole.h"

#include <atomic>
#include <thread>

using namespace Slapshot;
using namespace Slapshot::MegaDrive;

namespace {

	// A small hosted program written against HostedProgram.h. Each frame it sets the backdrop
	// to a colour from its frame counter and the pad, makes a PSG write, and counts frames in
	// "work RAM". It behaves as the contract asks: it returns as soon as EndFrame says stop.
	struct TestProgramState
	{
		uint8_t Ram[0x10000] = {};
		std::atomic<int> Runs{ 0 };
		std::atomic<bool> Returned{ false };
		std::thread::id Thread;
		int FailAtFrame = -1;
		int ReturnAtFrame = -1;
	};

	TestProgramState s_State;

	void RunTestProgram(const SlapshotHost* host)
	{
		s_State.Runs++;
		s_State.Returned = false;
		s_State.Thread = std::this_thread::get_id();
		std::fill(std::begin(s_State.Ram), std::end(s_State.Ram), uint8_t{ 0 });

		// Display on, backdrop colour 0 of palette 0.
		host->VdpWriteControl(host->Context, 0x8144);
		host->VdpWriteControl(host->Context, 0x8700);
		host->IoWrite(host->Context, 0xA10009, 0x40);

		for (int frame = 0;; frame++)
		{
			if (frame == s_State.FailAtFrame)
			{
				host->ReportError(host->Context, "deliberate failure");
				break;
			}
			if (frame == s_State.ReturnAtFrame)
				break;

			// Pad 1, TH high: bit 4 is B, active low.
			host->IoWrite(host->Context, 0xA10003, 0x40);
			bool pressed = (host->IoRead(host->Context, 0xA10003) & 0x10) == 0;

			uint16_t color = pressed ? 0x000E : static_cast<uint16_t>((frame & 7) << 9);
			host->VdpWriteControl(host->Context, 0xC000);
			host->VdpWriteControl(host->Context, 0x0000);
			host->VdpWriteData(host->Context, color);

			host->PsgWrite(host->Context, 1000, 0x9F);
			host->SramWrite(host->Context, 1, static_cast<uint8_t>(frame));

			s_State.Ram[0] = static_cast<uint8_t>(frame >> 8);
			s_State.Ram[1] = static_cast<uint8_t>(frame);

			if (host->EndFrame(host->Context))
				break;
		}
		s_State.Returned = true;
	}

	const SlapshotHostedProgram s_TestProgram = {
		"test", "Test Program", 0, nullptr, &RunTestProgram,
		[](uint32_t offset) { return s_State.Ram[offset & 0xFFFF]; },
		[](uint32_t offset, uint8_t value) { s_State.Ram[offset & 0xFFFF] = value; }
	};

	const SlapshotHostedProgram s_RomProgram = {
		"needs-rom", "ROM Program", 4, "a9993e364706816aba3e25717850c26c9cd0d89d", &RunTestProgram, nullptr, nullptr
	};

	uint32_t Backdrop(const Console& console)
	{
		return console.GetVdp().GetFramebuffer()[100 * Vdp::MaxWidth + 100];
	}

}

TEST_CASE("Hosted programs are registered and found by name")
{
	HostedProgramRegistry::Register(&s_TestProgram);
	HostedProgramRegistry::Register(&s_TestProgram);
	HostedProgramRegistry::Register(nullptr);
	CHECK(HostedProgramRegistry::Find("test") == &s_TestProgram);
	CHECK(HostedProgramRegistry::Find("missing") == nullptr);
	auto all = HostedProgramRegistry::GetAll();
	CHECK(std::count(all.begin(), all.end(), &s_TestProgram) == 1);
}

TEST_CASE("A hosted program runs one frame per RunFrame, in lockstep with the caller")
{
	s_State.FailAtFrame = -1;
	s_State.ReturnAtFrame = -1;
	int runsBefore = s_State.Runs;

	HostedConsole console(s_TestProgram, {}, VideoStandard::NTSC);
	REQUIRE_FALSE(console.HasFailed());
	CHECK(console.GetKind() == ConsoleKind::Hosted);
	// Nothing runs before the first frame is asked for.
	CHECK(s_State.Runs == runsBefore);

	for (int frame = 0; frame < 5; frame++)
	{
		console.RunFrame();
		CHECK(console.GetFrameCount() == static_cast<uint64_t>(frame + 1));
		// Between frames the program is parked: its state is exactly that of the frame just run.
		CHECK(console.ReadWorkRam16(0) == frame);
		CHECK(Backdrop(console) == Vdp::ColorToRGBA(static_cast<uint16_t>((frame & 7) << 9)));
	}
	CHECK(s_State.Thread != std::this_thread::get_id());
	CHECK(console.GetSaveRam().Read8(1) == 4);

	// Pads are read by the program from the console's controller ports.
	console.GetControllers().SetButtons(0, PadButton::B);
	console.RunFrame();
	CHECK(Backdrop(console) == Vdp::ColorToRGBA(0x000E));

	// Work RAM can be shared between frames.
	console.WriteWorkRam32(0x100, 0xDEADBEEF);
	CHECK(console.ReadWorkRam32(0x100) == 0xDEADBEEF);
	CHECK(console.ReadWorkRam(0x101) == 0xAD);

	// One frame of NTSC audio reached the sound system.
	CHECK(console.GetSound().GetOutputFrameCount() > 700);
}

TEST_CASE("Destroying or resetting a hosted console stops its program cleanly")
{
	s_State.FailAtFrame = -1;
	s_State.ReturnAtFrame = -1;
	{
		HostedConsole console(s_TestProgram, {}, VideoStandard::NTSC);
		console.RunFrame();
		console.RunFrame();
		CHECK(console.IsProgramRunning());

		int runs = s_State.Runs;
		console.Reset();
		CHECK(s_State.Returned);
		console.RunFrame();
		CHECK(s_State.Runs == runs + 1);
		CHECK(console.GetFrameCount() == 1);
		CHECK(console.ReadWorkRam16(0) == 0);
	}
	CHECK(s_State.Returned);

	// A console destroyed before it ran any frame never starts the program.
	int runs = s_State.Runs;
	{
		HostedConsole console(s_TestProgram, {}, VideoStandard::PAL);
	}
	CHECK(s_State.Runs == runs);
}

TEST_CASE("A program that reports an error or returns on its own leaves the console failed")
{
	Tests::QuietLog quiet;
	s_State.ReturnAtFrame = -1;

	s_State.FailAtFrame = 2;
	{
		HostedConsole console(s_TestProgram, {}, VideoStandard::NTSC);
		for (int frame = 0; frame < 5; frame++)
			console.RunFrame();
		CHECK(console.HasFailed());
		CHECK(console.GetError().find("deliberate failure") != std::string::npos);
		CHECK(console.GetFrameCount() == 2);
		CHECK_FALSE(console.IsProgramRunning());
	}

	s_State.FailAtFrame = -1;
	s_State.ReturnAtFrame = 1;
	{
		HostedConsole console(s_TestProgram, {}, VideoStandard::NTSC);
		console.RunFrame();
		console.RunFrame();
		CHECK(console.HasFailed());
		CHECK(console.GetError().find("stopped running") != std::string::npos);

		// A reset recovers.
		s_State.ReturnAtFrame = -1;
		console.Reset();
		CHECK_FALSE(console.HasFailed());
		console.RunFrame();
		CHECK(console.GetFrameCount() == 1);
	}
}

TEST_CASE("Only one hosted program runs at a time")
{
	Tests::QuietLog quiet;
	s_State.FailAtFrame = -1;
	s_State.ReturnAtFrame = -1;

	auto first = CreateScope<HostedConsole>(s_TestProgram, std::vector<uint8_t>{}, VideoStandard::NTSC);
	HostedConsole second(s_TestProgram, {}, VideoStandard::NTSC);
	CHECK(second.HasFailed());
	CHECK(second.GetError().find("already running") != std::string::npos);
	second.RunFrame();
	second.Reset();
	CHECK(second.GetFrameCount() == 0);

	// The failed console does not release the slot the first one holds...
	first->RunFrame();
	CHECK_FALSE(first->HasFailed());
	first.reset();
	// ...and once the first is gone another can start.
	HostedConsole third(s_TestProgram, {}, VideoStandard::NTSC);
	CHECK_FALSE(third.HasFailed());
}

TEST_CASE("A program's ROM requirement is checked before it runs")
{
	Tests::QuietLog quiet;
	std::vector<uint8_t> abc = { 'a', 'b', 'c', 'd' };
	CHECK(HostedConsole::ValidateRom(s_RomProgram, { 1, 2 }).find("is 2 bytes") != std::string::npos);
	CHECK(HostedConsole::ValidateRom(s_RomProgram, abc).find("SHA-1") != std::string::npos);
	CHECK(HostedConsole::ValidateRom(s_TestProgram, abc).empty());

	HostedConsole console(s_RomProgram, { 1, 2, 3 }, VideoStandard::NTSC);
	CHECK(console.HasFailed());
	console.RunFrame();
	CHECK(console.GetFrameCount() == 0);
}
