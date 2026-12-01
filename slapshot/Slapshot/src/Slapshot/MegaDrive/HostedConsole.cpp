#include "Slapshot/MegaDrive/HostedConsole.h"

#include "Slapshot/Core/Sha1.h"

#include <algorithm>
#include <atomic>

namespace Slapshot::MegaDrive {

	namespace {

		std::vector<const SlapshotHostedProgram*>& GetPrograms()
		{
			static std::vector<const SlapshotHostedProgram*> s_Programs;
			return s_Programs;
		}

		// Hosted programs keep their state in globals: one may run at a time per process.
		std::atomic<const SlapshotHostedProgram*> s_ActiveProgram{ nullptr };

	}

	void HostedProgramRegistry::Register(const SlapshotHostedProgram* program)
	{
		if (!program || !program->Name || !program->Run)
			return;
		auto& programs = GetPrograms();
		if (std::find(programs.begin(), programs.end(), program) == programs.end())
			programs.push_back(program);
	}

	const SlapshotHostedProgram* HostedProgramRegistry::Find(std::string_view name)
	{
		for (const SlapshotHostedProgram* program : GetPrograms())
		{
			if (name == program->Name)
				return program;
		}
		return nullptr;
	}

	std::vector<const SlapshotHostedProgram*> HostedProgramRegistry::GetAll()
	{
		return GetPrograms();
	}

	std::string HostedConsole::ValidateRom(const SlapshotHostedProgram& program, const std::vector<uint8_t>& rom)
	{
		if (program.RomSize == 0)
			return {};
		if (rom.size() != program.RomSize)
			return std::format("the ROM is {} bytes; {} needs the {}-byte cartridge dump", rom.size(), program.Title, program.RomSize);
		if (program.RomSha1)
		{
			std::string digest = Sha1::HexDigest(rom);
			if (digest != program.RomSha1)
				return std::format("the ROM's SHA-1 is {}; {} needs the dump with SHA-1 {}", digest, program.Title, program.RomSha1);
		}
		return {};
	}

	HostedConsole::HostedConsole(const SlapshotHostedProgram& program, std::vector<uint8_t> rom, VideoStandard standard)
		: Console(standard), m_Program(program), m_Rom(std::move(rom))
	{
		std::string romError = ValidateRom(program, m_Rom);
		if (!romError.empty())
		{
			Fail(romError);
			return;
		}

		m_Host.Context = this;
		m_Host.VdpWriteControl = [](void* context, uint16_t value) { From(context).m_Vdp.WriteControl(value); };
		m_Host.VdpWriteData = [](void* context, uint16_t value) { From(context).m_Vdp.WriteData(value); };
		m_Host.VdpReadData = [](void* context) { return From(context).m_Vdp.ReadData(); };
		m_Host.VdpReadStatus = [](void* context) { return From(context).m_Vdp.ReadStatus(); };
		m_Host.VdpReadHVCounter = [](void* context) { return From(context).m_Vdp.ReadHVCounter(); };
		m_Host.VdpGetRegister = [](void* context, uint32_t index) { return From(context).m_Vdp.GetRegister(index); };
		m_Host.PsgWrite = [](void* context, uint32_t time, uint8_t value)
		{
			HostedConsole& console = From(context);
			console.m_Sound.WritePsg(console.ClampTime(time), value);
		};
		m_Host.YmWrite = [](void* context, uint32_t time, uint8_t port, uint8_t value)
		{
			HostedConsole& console = From(context);
			console.m_Sound.WriteYm(console.ClampTime(time), port, value);
		};
		m_Host.YmReset = [](void* context, uint32_t time)
		{
			HostedConsole& console = From(context);
			console.m_Sound.ResetYm(console.ClampTime(time));
		};
		m_Host.IoRead = [](void* context, uint32_t address) { return From(context).m_Controllers.Read(address); };
		m_Host.IoWrite = [](void* context, uint32_t address, uint8_t value) { From(context).m_Controllers.Write(address, value); };
		m_Host.SramRead = [](void* context, uint32_t offset) { return From(context).m_SaveRam.Read8(offset); };
		m_Host.SramWrite = [](void* context, uint32_t offset, uint8_t value) { From(context).m_SaveRam.Write8(offset, value); };
		m_Host.EndFrame = [](void* context) { return From(context).OnEndFrame(); };
		m_Host.ReportError = [](void* context, const char* message) { From(context).OnReportError(message); };
		m_Host.FrameClocks = m_Timing.FrameClocks;
		m_Host.Rom = m_Rom.empty() ? nullptr : m_Rom.data();
		m_Host.RomSize = static_cast<uint32_t>(m_Rom.size());

		const SlapshotHostedProgram* expected = nullptr;
		if (!s_ActiveProgram.compare_exchange_strong(expected, &m_Program))
		{
			Fail(std::format("another hosted program ({}) is already running; only one can run at a time", expected->Title));
			return;
		}
		m_OwnsProgramSlot = true;

		Start();
	}

	HostedConsole::~HostedConsole()
	{
		Stop();
		if (m_OwnsProgramSlot)
			s_ActiveProgram.store(nullptr);
	}

	void HostedConsole::Start()
	{
		m_Vdp.Reset();
		m_Controllers.Reset();
		m_Sound.Reset();
		m_FrameCount = 0;
		m_LastSoundTime = 0;

		std::unique_lock lock(m_Mutex);
		m_StopRequested = false;
		m_ProgramFinished = false;
		m_Turn = Turn::Caller;
		lock.unlock();

		pthread_attr_t attributes;
		pthread_attr_init(&attributes);
		pthread_attr_setstacksize(&attributes, c_StackSize);
		int result = pthread_create(&m_Thread, &attributes, &HostedConsole::ThreadEntry, this);
		pthread_attr_destroy(&attributes);
		if (result != 0)
		{
			std::scoped_lock failedLock(m_Mutex);
			m_ProgramFinished = true;
			Fail(std::format("could not start a thread for {} (error {})", m_Program.Title, result));
			return;
		}
		m_ThreadStarted = true;
	}

	void* HostedConsole::ThreadEntry(void* console)
	{
		static_cast<HostedConsole*>(console)->ThreadMain();
		return nullptr;
	}

	void HostedConsole::Stop()
	{
		if (!m_ThreadStarted)
			return;

		{
			std::unique_lock lock(m_Mutex);
			m_StopRequested = true;
			// The program waits for its turn (at start or at a frame end); give it one so it can
			// see the stop request and return.
			m_Turn = Turn::Program;
			m_Condition.notify_all();
		}
		pthread_join(m_Thread, nullptr);
		m_ThreadStarted = false;
	}

	void HostedConsole::ThreadMain()
	{
		{
			// Wait for the first RunFrame (or a stop before any frame ran).
			std::unique_lock lock(m_Mutex);
			m_Condition.wait(lock, [this] { return m_Turn == Turn::Program; });
			if (m_StopRequested)
			{
				m_ProgramFinished = true;
				m_Turn = Turn::Caller;
				m_Condition.notify_all();
				return;
			}
		}

		m_Program.Run(&m_Host);

		std::unique_lock lock(m_Mutex);
		if (!m_StopRequested)
			Fail(std::format("{} stopped running", m_Program.Title));
		m_ProgramFinished = true;
		m_Turn = Turn::Caller;
		m_Condition.notify_all();
	}

	bool HostedConsole::IsProgramRunning() const
	{
		std::scoped_lock lock(m_Mutex);
		return !m_ProgramFinished;
	}

	void HostedConsole::Reset()
	{
		if (!m_OwnsProgramSlot)
			return;
		Stop();
		ClearError();
		Start();
	}

	void HostedConsole::RunFrame()
	{
		if (HasFailed() || !m_ThreadStarted)
			return;

		std::unique_lock lock(m_Mutex);
		if (m_ProgramFinished)
			return;
		m_Turn = Turn::Program;
		m_Condition.notify_all();
		m_Condition.wait(lock, [this] { return m_Turn == Turn::Caller; });
	}

	uint32_t HostedConsole::ClampTime(uint32_t time)
	{
		// Times must not run backwards within a frame or past its end.
		time = std::clamp(time, m_LastSoundTime, m_Timing.FrameClocks);
		m_LastSoundTime = time;
		return time;
	}

	void HostedConsole::RenderFrame()
	{
		// The picture is made from the VDP's state at the program's vertical-blank wait. Lines are
		// stepped one by one so line-based state (the H interrupt counter, the blanking flags)
		// moves as on the console.
		while (m_Vdp.GetLine() != 0)
		{
			m_Vdp.BeginLine();
			m_Vdp.EnterHBlank();
			m_Vdp.EndLine();
		}
		uint32_t lines = m_Vdp.GetLinesPerFrame();
		for (uint32_t line = 0; line < lines; line++)
		{
			m_Vdp.BeginLine();
			m_Vdp.EnterHBlank();
			m_Vdp.EndLine();
		}
		// A hosted program runs its vertical interrupt code itself at the start of the next frame.
		m_Vdp.AcknowledgeInterrupt(6);
		m_Vdp.AcknowledgeInterrupt(4);
	}

	int HostedConsole::OnEndFrame()
	{
		// Program thread: finish this frame...
		RenderFrame();
		m_Sound.EndFrame(m_Timing.FrameClocks);
		m_Controllers.OnFrame();
		m_LastSoundTime = 0;
		m_FrameCount++;

		// ...hand control back to the caller and wait for the next frame.
		std::unique_lock lock(m_Mutex);
		m_Turn = Turn::Caller;
		m_Condition.notify_all();
		m_Condition.wait(lock, [this] { return m_Turn == Turn::Program; });
		return m_StopRequested ? 1 : 0;
	}

	void HostedConsole::OnReportError(const char* message)
	{
		Fail(std::format("{}: {}", m_Program.Title, message ? message : "unknown error"));
	}

	uint8_t HostedConsole::ReadWorkRam(uint32_t offset) const
	{
		return m_Program.ReadWorkRam ? m_Program.ReadWorkRam(offset & 0xFFFF) : 0;
	}

	void HostedConsole::WriteWorkRam(uint32_t offset, uint8_t value)
	{
		if (m_Program.WriteWorkRam)
			m_Program.WriteWorkRam(offset & 0xFFFF, value);
	}

}
