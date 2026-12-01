#pragma once

#include "Slapshot/MegaDrive/Console.h"
#include "Slapshot/MegaDrive/HostedProgram.h"

#include <condition_variable>
#include <mutex>
#include <string>
#include <string_view>
#include <pthread.h>
#include <vector>

namespace Slapshot::MegaDrive {

	// Programs compiled into the executable, looked up by name from module files.
	class HostedProgramRegistry
	{
	public:
		static void Register(const SlapshotHostedProgram* program);
		static const SlapshotHostedProgram* Find(std::string_view name);
		static std::vector<const SlapshotHostedProgram*> GetAll();
	};

	// Runs a hosted program (HostedProgram.h) against this console's hardware.
	//
	// The program runs on its own thread, but never at the same time as the caller: RunFrame()
	// hands control to the program and waits until it reaches the end of its frame, so the
	// program behaves exactly as if it ran on the calling thread. That makes every run
	// deterministic and lets the hardware be used from both sides without locks.
	class HostedConsole : public Console
	{
	public:
		// `rom` must match the program's declared size and SHA-1 (when it declares them). Check
		// HasFailed() after construction.
		HostedConsole(const SlapshotHostedProgram& program, std::vector<uint8_t> rom, VideoStandard standard);
		~HostedConsole() override;

		ConsoleKind GetKind() const override { return ConsoleKind::Hosted; }
		void Reset() override;
		void RunFrame() override;

		uint8_t ReadWorkRam(uint32_t offset) const override;
		void WriteWorkRam(uint32_t offset, uint8_t value) override;

		const SlapshotHostedProgram& GetProgram() const { return m_Program; }
		bool IsProgramRunning() const;

		// Checks a ROM image against a program's requirements; returns an empty string when it fits.
		static std::string ValidateRom(const SlapshotHostedProgram& program, const std::vector<uint8_t>& rom);
	private:
		void Start();
		void Stop();
		void ThreadMain();
		static void* ThreadEntry(void* console);

		// Called on the program thread through the SlapshotHost table.
		int OnEndFrame();
		void OnReportError(const char* message);
		void RenderFrame();
		uint32_t ClampTime(uint32_t time);

		static HostedConsole& From(void* context) { return *static_cast<HostedConsole*>(context); }
	private:
		enum class Turn : uint8_t
		{
			Caller, Program
		};

		const SlapshotHostedProgram& m_Program;
		std::vector<uint8_t> m_Rom;
		SlapshotHost m_Host{};

		// The program's stack: game code written for a 68000 may recurse deeply or keep large
		// locals, so it gets an explicit stack rather than the platform's thread default
		// (512 KB on macOS).
		static constexpr size_t c_StackSize = 16 * 1024 * 1024;

		pthread_t m_Thread{};
		bool m_ThreadStarted = false;
		bool m_OwnsProgramSlot = false;
		mutable std::mutex m_Mutex;
		std::condition_variable m_Condition;
		Turn m_Turn = Turn::Caller;
		bool m_StopRequested = false;
		bool m_ProgramFinished = true;
		bool m_InFrame = false;
		uint32_t m_LastSoundTime = 0;
	};

}
