#include "Slapshot/MegaDrive/EmulatedConsole.h"

#include <algorithm>
#include <cstring>

namespace Slapshot::MegaDrive {

	namespace {

		constexpr uint32_t c_68000Divider = 7;
		constexpr uint32_t c_Z80Divider = 15;
		constexpr uint32_t c_StateMagic = 0x53534D44; // "SSMD"
		constexpr uint32_t c_StateVersion = 1;

		// The cartridge header's save RAM declaration: "RA", a type byte pair, start and end.
		bool ReadSaveRamHeader(const std::vector<uint8_t>& rom, uint32_t& start, uint32_t& end)
		{
			if (rom.size() < 0x1BC || rom[0x1B0] != 'R' || rom[0x1B1] != 'A')
				return false;
			auto read32 = [&](size_t offset) { return static_cast<uint32_t>(rom[offset]) << 24 | rom[offset + 1] << 16 | rom[offset + 2] << 8 | rom[offset + 3]; };
			start = read32(0x1B4);
			end = read32(0x1B8);
			return end > start && end - start < 0x100000 && start >= 0x200000 && end < 0x400000;
		}

		template<typename T>
		void Append(std::vector<uint8_t>& out, const T& value)
		{
			static_assert(std::is_trivially_copyable_v<T>);
			const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
			out.insert(out.end(), bytes, bytes + sizeof(T));
		}

		void AppendBlock(std::vector<uint8_t>& out, std::span<const uint8_t> block)
		{
			Append(out, static_cast<uint32_t>(block.size()));
			out.insert(out.end(), block.begin(), block.end());
		}

		class Reader
		{
		public:
			explicit Reader(std::span<const uint8_t> data)
				: m_Data(data)
			{
			}

			template<typename T>
			bool Read(T& value)
			{
				static_assert(std::is_trivially_copyable_v<T>);
				if (m_Data.size() - m_Position < sizeof(T))
					return false;
				std::memcpy(&value, m_Data.data() + m_Position, sizeof(T));
				m_Position += sizeof(T);
				return true;
			}

			bool ReadBlock(std::span<const uint8_t>& block)
			{
				uint32_t size = 0;
				if (!Read(size) || m_Data.size() - m_Position < size)
					return false;
				block = m_Data.subspan(m_Position, size);
				m_Position += size;
				return true;
			}

			bool AtEnd() const { return m_Position == m_Data.size(); }
		private:
			std::span<const uint8_t> m_Data;
			size_t m_Position = 0;
		};

	}

	class EmulatedConsole::CpuBus : public M68000Bus
	{
	public:
		explicit CpuBus(EmulatedConsole& console)
			: m_Console(console)
		{
		}

		uint8_t Read8(uint32_t address) override { return m_Console.CpuRead8(address); }
		uint16_t Read16(uint32_t address) override { return m_Console.CpuRead16(address); }
		void Write8(uint32_t address, uint8_t value) override { m_Console.CpuWrite8(address, value); }
		void Write16(uint32_t address, uint16_t value) override { m_Console.CpuWrite16(address, value); }

		uint8_t AcknowledgeInterrupt(uint8_t level) override
		{
			m_Console.m_Vdp.AcknowledgeInterrupt(level);
			m_Console.UpdateInterrupts();
			return AutoVector;
		}

		// The Mega Drive's bus arbiter does not complete TAS's write cycle.
		bool IsTasWriteEnabled() const override { return false; }
	private:
		EmulatedConsole& m_Console;
	};

	class EmulatedConsole::SoundCpuBus : public Z80Bus
	{
	public:
		explicit SoundCpuBus(EmulatedConsole& console)
			: m_Console(console)
		{
		}

		uint8_t Read(uint16_t address) override { return m_Console.SoundRead(address); }
		void Write(uint16_t address, uint8_t value) override { m_Console.SoundWrite(address, value); }
		// The Z80's I/O space is not connected; reads see the data bus pulled high.
		uint8_t ReadPort(uint16_t port) override { (void)port; return 0xFF; }
		void WritePort(uint16_t port, uint8_t value) override { (void)port; (void)value; }
	private:
		EmulatedConsole& m_Console;
	};

	class EmulatedConsole::DmaBus : public VdpBus
	{
	public:
		explicit DmaBus(EmulatedConsole& console)
			: m_Console(console)
		{
		}

		uint16_t ReadDmaWord(uint32_t address) override
		{
			// DMA reads ROM and RAM; it never reaches the I/O area.
			address &= 0xFFFFFE;
			if (address >= 0xE00000)
				return static_cast<uint16_t>(m_Console.m_WorkRam[address & 0xFFFF] << 8 | m_Console.m_WorkRam[(address + 1) & 0xFFFF]);
			if (address + 1 < m_Console.m_Rom.size())
				return static_cast<uint16_t>(m_Console.m_Rom[address] << 8 | m_Console.m_Rom[address + 1]);
			return 0xFFFF;
		}
	private:
		EmulatedConsole& m_Console;
	};

	EmulatedConsole::EmulatedConsole(std::vector<uint8_t> rom, VideoStandard standard)
		: Console(standard), m_Rom(std::move(rom)),
		  m_CpuBus(CreateScope<CpuBus>(*this)), m_SoundBus(CreateScope<SoundCpuBus>(*this)), m_DmaBus(CreateScope<DmaBus>(*this)),
		  m_M68000(*m_CpuBus), m_Z80(*m_SoundBus)
	{
		if (m_Rom.size() < 0x200)
		{
			Fail(std::format("the ROM is {} bytes; a Mega Drive cartridge has at least a 512-byte header", m_Rom.size()));
			return;
		}
		if (m_Rom.size() > MaxRomSize)
		{
			Fail(std::format("the ROM is {} bytes; cartridges larger than 4 MB (bank-switching mappers) are not supported", m_Rom.size()));
			return;
		}
		if (m_Rom.size() % 2 != 0)
			m_Rom.push_back(0xFF);

		uint32_t start = 0, end = 0;
		if (ReadSaveRamHeader(m_Rom, start, end))
		{
			m_SaveRamEnabled = true;
			m_SaveRam = SaveRam(start & ~1u, (end - (start & ~1u)) / 2 + 1, (start & 1) ? SaveRam::Lanes::OddBytes : SaveRam::Lanes::EvenBytes);
		}

		m_Vdp.SetBus(m_DmaBus.get());
		PowerOn();
	}

	EmulatedConsole::~EmulatedConsole() = default;

	void EmulatedConsole::PowerOn()
	{
		std::memset(m_WorkRam, 0, sizeof(m_WorkRam));
		std::memset(m_Z80Ram, 0, sizeof(m_Z80Ram));
		m_Vdp.Reset();
		m_Controllers.Reset();
		m_Sound.Reset();
		m_Z80BusRequested = false;
		m_Z80Reset = true;
		m_Z80Bank = 0;
		m_Time = 0;
		m_M68000Time = 0;
		m_Z80Time = 0;
		m_LineStarted = false;
		m_InHBlank = false;
		m_FrameCount = 0;
		m_BreakpointHit = false;
		m_ResumeFrom = -1;
		m_Z80.Reset();
		m_M68000.Reset();
	}

	void EmulatedConsole::Reset()
	{
		if (m_Rom.size() < 0x200 || m_Rom.size() > MaxRomSize)
			return;
		ClearError();
		PowerOn();
	}

	// --- Time ----------------------------------------------------------------------------------

	uint32_t EmulatedConsole::CpuTime() const
	{
		int64_t time = m_M68000RunStartTime + static_cast<int64_t>(m_M68000.GetTotalCycles() - m_M68000RunStartCycles) * c_68000Divider;
		return static_cast<uint32_t>(std::clamp<int64_t>(time, 0, m_Timing.FrameClocks));
	}

	uint32_t EmulatedConsole::SoundTime() const
	{
		int64_t time = m_Z80RunStartTime + static_cast<int64_t>(m_Z80.GetTotalCycles() - m_Z80RunStartCycles) * c_Z80Divider;
		return static_cast<uint32_t>(std::clamp<int64_t>(time, 0, m_Timing.FrameClocks));
	}

	bool EmulatedConsole::IsZ80Running() const
	{
		return !m_Z80Reset && !m_Z80BusRequested;
	}

	void EmulatedConsole::UpdateInterrupts()
	{
		m_M68000.SetInterruptLevel(m_Vdp.GetInterruptLevel());
	}

	void EmulatedConsole::RunCpus(uint32_t until, bool singleStep)
	{
		// 68000
		m_M68000RunStartCycles = m_M68000.GetTotalCycles();
		m_M68000RunStartTime = m_M68000Time;
		if (singleStep)
		{
			m_M68000Time += static_cast<int64_t>(m_M68000.Step()) * c_68000Divider;
		}
		else if (m_Breakpoints.empty())
		{
			int64_t budget = (static_cast<int64_t>(until) - m_M68000Time + c_68000Divider - 1) / c_68000Divider;
			if (budget > 0)
				m_M68000Time += static_cast<int64_t>(m_M68000.Run(static_cast<int32_t>(budget))) * c_68000Divider;
		}
		else
		{
			while (m_M68000Time < static_cast<int64_t>(until))
			{
				uint32_t pc = m_M68000.GetPC();
				if (m_Breakpoints.contains(pc) && static_cast<int64_t>(pc) != m_ResumeFrom && !m_M68000.IsStopped())
				{
					m_BreakpointHit = true;
					break;
				}
				m_ResumeFrom = -1;
				m_M68000Time += static_cast<int64_t>(m_M68000.Step()) * c_68000Divider;
				m_M68000RunStartCycles = m_M68000.GetTotalCycles();
				m_M68000RunStartTime = m_M68000Time;
			}
		}
		if (m_M68000.IsHalted())
			Fail("the 68000 halted (a double bus or address error)");

		// Z80: catches up to wherever the 68000 got.
		int64_t z80Target = singleStep || m_BreakpointHit ? std::min<int64_t>(m_M68000Time, until) : until;
		if (IsZ80Running())
		{
			m_Z80RunStartCycles = m_Z80.GetTotalCycles();
			m_Z80RunStartTime = m_Z80Time;
			int64_t budget = (z80Target - m_Z80Time + c_Z80Divider - 1) / c_Z80Divider;
			if (budget > 0)
				m_Z80Time += static_cast<int64_t>(m_Z80.Run(static_cast<int32_t>(budget))) * c_Z80Divider;
		}
		else
		{
			m_Z80Time = std::max(m_Z80Time, z80Target);
		}
	}

	void EmulatedConsole::Advance(uint32_t target, bool singleStep)
	{
		const uint32_t lineClocks = Vdp::MasterClocksPerLine;
		while (m_Time < target || singleStep)
		{
			uint32_t lineStart = (m_Time / lineClocks) * lineClocks;
			if (!m_LineStarted)
			{
				m_Vdp.BeginLine();
				m_Z80.SetInterruptLine(m_Vdp.IsZ80InterruptAsserted());
				UpdateInterrupts();
				m_LineStarted = true;
				m_InHBlank = false;
			}

			// The next stop: the end of the slice, the start of horizontal blanking, the end of
			// the line, or the target, whichever comes first.
			uint32_t next = lineStart + lineClocks;
			if (!m_InHBlank)
				next = std::min(next, lineStart + HBlankStart);
			next = std::min({ next, m_Time + SliceClocks, std::max(target, m_Time + 1) });

			m_Vdp.SetLineProgress(m_Time - lineStart);
			RunCpus(next, singleStep);
			if (m_BreakpointHit || HasFailed())
			{
				// Time stands where the 68000 stopped.
				m_Time = static_cast<uint32_t>(std::clamp<int64_t>(m_M68000Time, m_Time, next));
				return;
			}

			uint32_t reached = singleStep ? static_cast<uint32_t>(std::clamp<int64_t>(m_M68000Time, m_Time, next)) : next;
			if (singleStep && reached < next)
			{
				m_Time = reached;
				return;
			}
			m_Time = next;

			if (!m_InHBlank && m_Time >= lineStart + HBlankStart)
			{
				m_Vdp.EnterHBlank();
				UpdateInterrupts();
				m_InHBlank = true;
			}
			if (m_Time >= lineStart + lineClocks)
			{
				m_Vdp.EndLine();
				m_LineStarted = false;
			}

			if (m_Time >= m_Timing.FrameClocks)
			{
				m_Sound.EndFrame(m_Timing.FrameClocks);
				m_Controllers.AdvanceTime(m_Timing.FrameClocks);
				m_Time = 0;
				m_M68000Time -= m_Timing.FrameClocks;
				m_Z80Time -= m_Timing.FrameClocks;
				m_FrameCount++;
				return;
			}
			if (singleStep)
				return;
		}
	}

	void EmulatedConsole::RunFrame()
	{
		if (HasFailed())
		{
			m_LastStop = StopReason::Halted;
			return;
		}

		// Resuming from a breakpoint: the instruction there runs before breakpoints apply again.
		if (m_BreakpointHit)
		{
			m_ResumeFrom = m_M68000.GetPC();
			m_BreakpointHit = false;
		}

		uint64_t frame = m_FrameCount;
		while (m_FrameCount == frame && !m_BreakpointHit && !HasFailed())
			Advance(m_Timing.FrameClocks, false);

		m_LastStop = HasFailed() ? StopReason::Halted : (m_BreakpointHit ? StopReason::Breakpoint : StopReason::FrameComplete);
	}

	void EmulatedConsole::StepInstruction()
	{
		if (HasFailed())
		{
			m_LastStop = StopReason::Halted;
			return;
		}
		m_BreakpointHit = false;
		m_ResumeFrom = -1;
		Advance(m_Time + 1, true);
		m_LastStop = HasFailed() ? StopReason::Halted : StopReason::Stepped;
	}

	void EmulatedConsole::AddBreakpoint(uint32_t address)
	{
		m_Breakpoints.insert(address & M68000::AddressMask);
	}

	void EmulatedConsole::RemoveBreakpoint(uint32_t address)
	{
		m_Breakpoints.erase(address & M68000::AddressMask);
	}

	void EmulatedConsole::ClearBreakpoints()
	{
		m_Breakpoints.clear();
	}

	// --- 68000 address space -------------------------------------------------------------------

	uint8_t EmulatedConsole::CpuRead8(uint32_t address)
	{
		address &= 0xFFFFFF;
		if (address < 0x400000)
		{
			if (m_SaveRamEnabled && m_SaveRam.Contains(address))
				return m_SaveRam.Read8(address - m_SaveRam.GetBaseAddress());
			return address < m_Rom.size() ? m_Rom[address] : 0xFF;
		}
		if (address >= 0xE00000)
			return m_WorkRam[address & 0xFFFF];
		if (address >= 0xA00000 && address < 0xA10000)
			return ReadZ80Area(address);
		if (address >= 0xA10000 && address < 0xA10020)
			return m_Controllers.Read(address);
		if ((address & 0xFFFF00) == 0xA11100)
			// Bit 0 of the high byte: 0 when the 68000 has the Z80's bus.
			return (address & 1) ? 0x00 : static_cast<uint8_t>((m_Z80BusRequested && !m_Z80Reset) ? 0x00 : 0x01);
		if (address >= 0xC00000 && address < 0xC00020)
		{
			uint16_t word = CpuRead16(address & ~1u);
			return (address & 1) ? static_cast<uint8_t>(word) : static_cast<uint8_t>(word >> 8);
		}
		return 0xFF;
	}

	uint16_t EmulatedConsole::CpuRead16(uint32_t address)
	{
		address &= 0xFFFFFE;
		if (address < 0x400000 && !(m_SaveRamEnabled && m_SaveRam.Contains(address)))
			return address + 1 < m_Rom.size() ? static_cast<uint16_t>(m_Rom[address] << 8 | m_Rom[address + 1]) : 0xFFFF;
		if (address >= 0xE00000)
			return static_cast<uint16_t>(m_WorkRam[address & 0xFFFF] << 8 | m_WorkRam[(address + 1) & 0xFFFF]);
		if (address >= 0xC00000 && address < 0xC00020)
		{
			m_Vdp.SetLineProgress(CpuTime() % Vdp::MasterClocksPerLine);
			switch (address & 0x1C)
			{
				case 0x00: return m_Vdp.ReadData();
				case 0x04: return m_Vdp.ReadStatus();
				case 0x08: case 0x0C: return m_Vdp.ReadHVCounter();
				default: return 0xFFFF;
			}
		}
		return static_cast<uint16_t>(CpuRead8(address) << 8 | CpuRead8(address + 1));
	}

	void EmulatedConsole::CpuWrite8(uint32_t address, uint8_t value)
	{
		address &= 0xFFFFFF;
		if (address >= 0xE00000)
		{
			m_WorkRam[address & 0xFFFF] = value;
			return;
		}
		if (address < 0x400000)
		{
			if (m_SaveRamEnabled && m_SaveRam.Contains(address))
				m_SaveRam.Write8(address - m_SaveRam.GetBaseAddress(), value);
			return;
		}
		if (address >= 0xA00000 && address < 0xA10000)
		{
			WriteZ80Area(address, value);
			return;
		}
		if (address >= 0xA10000 && address < 0xA10020)
		{
			m_Controllers.Write(address, value);
			return;
		}
		if ((address & 0xFFFF00) == 0xA11100)
		{
			if (!(address & 1))
				m_Z80BusRequested = (value & 1) != 0;
			return;
		}
		if ((address & 0xFFFF00) == 0xA11200)
		{
			if (!(address & 1))
				SetZ80Reset((value & 1) == 0);
			return;
		}
		if (address >= 0xC00000 && address < 0xC00020)
		{
			if ((address & 0x1F) == 0x11 || (address & 0x1F) == 0x13 || (address & 0x1F) == 0x15 || (address & 0x1F) == 0x17)
			{
				m_Sound.WritePsg(CpuTime(), value);
				return;
			}
			// A byte write reaches the VDP as the byte repeated in both halves of the word.
			CpuWrite16(address & ~1u, static_cast<uint16_t>(value << 8 | value));
		}
	}

	void EmulatedConsole::CpuWrite16(uint32_t address, uint16_t value)
	{
		address &= 0xFFFFFE;
		if (address >= 0xE00000)
		{
			m_WorkRam[address & 0xFFFF] = static_cast<uint8_t>(value >> 8);
			m_WorkRam[(address + 1) & 0xFFFF] = static_cast<uint8_t>(value);
			return;
		}
		if (address >= 0xC00000 && address < 0xC00020)
		{
			m_Vdp.SetLineProgress(CpuTime() % Vdp::MasterClocksPerLine);
			switch (address & 0x1C)
			{
				case 0x00: m_Vdp.WriteData(value); break;
				case 0x04: m_Vdp.WriteControl(value); break;
				case 0x10: m_Sound.WritePsg(CpuTime(), static_cast<uint8_t>(value)); break;
				default: break;
			}
			UpdateInterrupts();
			return;
		}
		if ((address & 0xFFFF00) == 0xA11100 || (address & 0xFFFF00) == 0xA11200)
		{
			CpuWrite8(address, static_cast<uint8_t>(value >> 8));
			return;
		}
		if (address >= 0xA00000 && address < 0xA10000)
		{
			// The Z80 area is 8 bits wide: a word write stores the high byte.
			WriteZ80Area(address, static_cast<uint8_t>(value >> 8));
			return;
		}
		CpuWrite8(address, static_cast<uint8_t>(value >> 8));
		CpuWrite8(address + 1, static_cast<uint8_t>(value));
	}

	uint8_t EmulatedConsole::ReadZ80Area(uint32_t address)
	{
		// Without the bus the 68000 reads open bus.
		if (!m_Z80BusRequested && !m_Z80Reset)
			return 0xFF;
		uint32_t offset = address & 0xFFFF;
		if (offset < 0x4000)
			return m_Z80Ram[offset & 0x1FFF];
		if (offset < 0x6000)
			return m_Sound.ReadYmStatus(CpuTime());
		return 0xFF;
	}

	void EmulatedConsole::WriteZ80Area(uint32_t address, uint8_t value)
	{
		if (!m_Z80BusRequested && !m_Z80Reset)
			return;
		uint32_t offset = address & 0xFFFF;
		if (offset < 0x4000)
			m_Z80Ram[offset & 0x1FFF] = value;
		else if (offset < 0x6000)
			m_Sound.WriteYm(CpuTime(), static_cast<uint8_t>(offset & 3), value);
		else if (offset < 0x6100)
			m_Z80Bank = ((m_Z80Bank >> 1) | ((value & 1u) << 8)) & 0x1FF;
		else if (offset >= 0x7F00 && offset < 0x7F20 && (offset & 0x1F) >= 0x10 && (offset & 1))
			m_Sound.WritePsg(CpuTime(), value);
	}

	void EmulatedConsole::SetZ80Reset(bool asserted)
	{
		if (asserted && !m_Z80Reset)
		{
			m_Z80.Reset();
			m_Sound.ResetYm(CpuTime());
		}
		m_Z80Reset = asserted;
	}

	// --- Z80 address space ---------------------------------------------------------------------

	uint8_t EmulatedConsole::SoundRead(uint16_t address)
	{
		if (address < 0x4000)
			return m_Z80Ram[address & 0x1FFF];
		if (address < 0x6000)
			return m_Sound.ReadYmStatus(SoundTime());
		if (address >= 0x8000)
		{
			// The bank window reads 68000 memory (ROM and RAM; not the I/O areas).
			uint32_t target = (m_Z80Bank << 15) | (address & 0x7FFF);
			if (target < 0x400000)
				return target < m_Rom.size() ? m_Rom[target] : 0xFF;
			if (target >= 0xE00000)
				return m_WorkRam[target & 0xFFFF];
			return 0xFF;
		}
		return 0xFF;
	}

	void EmulatedConsole::SoundWrite(uint16_t address, uint8_t value)
	{
		if (address < 0x4000)
			m_Z80Ram[address & 0x1FFF] = value;
		else if (address < 0x6000)
			m_Sound.WriteYm(SoundTime(), static_cast<uint8_t>(address & 3), value);
		else if (address < 0x6100)
			m_Z80Bank = ((m_Z80Bank >> 1) | ((value & 1u) << 8)) & 0x1FF;
		else if (address == 0x7F11 || address == 0x7F13 || address == 0x7F15 || address == 0x7F17)
			m_Sound.WritePsg(SoundTime(), value);
		else if (address >= 0x8000)
		{
			uint32_t target = (m_Z80Bank << 15) | (address & 0x7FFF);
			if (target >= 0xE00000)
				m_WorkRam[target & 0xFFFF] = value;
		}
	}

	// --- Inspection ----------------------------------------------------------------------------

	uint8_t EmulatedConsole::ReadWorkRam(uint32_t offset) const
	{
		return m_WorkRam[offset & 0xFFFF];
	}

	void EmulatedConsole::WriteWorkRam(uint32_t offset, uint8_t value)
	{
		m_WorkRam[offset & 0xFFFF] = value;
	}

	uint8_t EmulatedConsole::Peek8(uint32_t address) const
	{
		address &= 0xFFFFFF;
		if (address < 0x400000)
		{
			if (m_SaveRamEnabled && m_SaveRam.Contains(address))
				return m_SaveRam.Read8(address - m_SaveRam.GetBaseAddress());
			return address < m_Rom.size() ? m_Rom[address] : 0xFF;
		}
		if (address >= 0xE00000)
			return m_WorkRam[address & 0xFFFF];
		if (address >= 0xA00000 && address < 0xA04000)
			return m_Z80Ram[address & 0x1FFF];
		return 0xFF;
	}

	uint16_t EmulatedConsole::Peek16(uint32_t address) const
	{
		return static_cast<uint16_t>(Peek8(address) << 8 | Peek8(address + 1));
	}

	bool EmulatedConsole::Poke8(uint32_t address, uint8_t value)
	{
		address &= 0xFFFFFF;
		if (address >= 0xE00000)
		{
			m_WorkRam[address & 0xFFFF] = value;
			return true;
		}
		if (address >= 0xA00000 && address < 0xA04000)
		{
			m_Z80Ram[address & 0x1FFF] = value;
			return true;
		}
		return false;
	}

	std::string EmulatedConsole::GetCartridgeName() const
	{
		std::string name(reinterpret_cast<const char*>(&m_Rom[0x150]), 48);
		for (char& c : name)
		{
			if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7E)
				c = ' ';
		}
		size_t first = name.find_first_not_of(' ');
		if (first == std::string::npos)
			return {};
		size_t last = name.find_last_not_of(' ');
		// Collapse runs of spaces that headers use for padding.
		std::string trimmed;
		for (size_t i = first; i <= last; i++)
		{
			if (name[i] == ' ' && !trimmed.empty() && trimmed.back() == ' ')
				continue;
			trimmed += name[i];
		}
		return trimmed;
	}

	// --- Save states ---------------------------------------------------------------------------

	std::vector<uint8_t> EmulatedConsole::SaveState() const
	{
		std::vector<uint8_t> out;
		Append(out, c_StateMagic);
		Append(out, c_StateVersion);
		Append(out, static_cast<uint32_t>(m_Rom.size()));
		Append(out, static_cast<uint8_t>(m_Standard));
		// Guards against loading a state written by a build with different state layouts.
		Append(out, static_cast<uint32_t>(sizeof(M68000State) << 16 | sizeof(Z80State)));
		Append(out, static_cast<uint32_t>(sizeof(Ym2612::State)));
		Append(out, static_cast<uint32_t>(sizeof(Psg::State)));

		Append(out, m_M68000.GetState());
		Append(out, m_Z80.GetState());
		Append(out, m_Z80.GetInterruptLine());
		AppendBlock(out, { m_WorkRam, WorkRamSize });
		AppendBlock(out, { m_Z80Ram, Z80RamSize });
		AppendBlock(out, m_SaveRam.GetData());
		std::vector<uint8_t> vdp;
		m_Vdp.Serialize(vdp);
		AppendBlock(out, vdp);
		AppendBlock(out, m_Controllers.Serialize());
		Append(out, m_Sound.GetYm2612().GetState());
		Append(out, m_Sound.GetPsg().GetState());
		Append(out, m_Z80BusRequested);
		Append(out, m_Z80Reset);
		Append(out, m_Z80Bank);
		Append(out, m_Time);
		Append(out, m_M68000Time);
		Append(out, m_Z80Time);
		Append(out, m_LineStarted);
		Append(out, m_InHBlank);
		Append(out, m_FrameCount);
		return out;
	}

	bool EmulatedConsole::LoadState(std::span<const uint8_t> data)
	{
		Reader reader(data);
		uint32_t magic = 0, version = 0, romSize = 0, cpuSizes = 0, ymSize = 0, psgSize = 0;
		uint8_t standard = 0;
		if (!reader.Read(magic) || magic != c_StateMagic || !reader.Read(version) || version != c_StateVersion
			|| !reader.Read(romSize) || romSize != m_Rom.size() || !reader.Read(standard) || standard != static_cast<uint8_t>(m_Standard)
			|| !reader.Read(cpuSizes) || cpuSizes != (sizeof(M68000State) << 16 | sizeof(Z80State))
			|| !reader.Read(ymSize) || ymSize != sizeof(Ym2612::State) || !reader.Read(psgSize) || psgSize != sizeof(Psg::State))
			return false;

		M68000State m68k;
		Z80State z80;
		bool z80Interrupt = false;
		std::span<const uint8_t> workRam, z80Ram, saveRam, vdp, controllers;
		Ym2612::State ym;
		Psg::State psg;
		bool busRequested = false, z80Reset = false, lineStarted = false, inHBlank = false;
		uint32_t bank = 0, time = 0;
		int64_t m68kTime = 0, z80Time = 0;
		uint64_t frames = 0;

		bool ok = reader.Read(m68k) && reader.Read(z80) && reader.Read(z80Interrupt)
			&& reader.ReadBlock(workRam) && workRam.size() == WorkRamSize
			&& reader.ReadBlock(z80Ram) && z80Ram.size() == Z80RamSize
			&& reader.ReadBlock(saveRam) && saveRam.size() == m_SaveRam.GetData().size()
			&& reader.ReadBlock(vdp) && reader.ReadBlock(controllers)
			&& reader.Read(ym) && reader.Read(psg)
			&& reader.Read(busRequested) && reader.Read(z80Reset) && reader.Read(bank) && reader.Read(time)
			&& reader.Read(m68kTime) && reader.Read(z80Time) && reader.Read(lineStarted) && reader.Read(inHBlank)
			&& reader.Read(frames) && reader.AtEnd();
		if (!ok || time >= m_Timing.FrameClocks || bank > 0x1FF)
			return false;

		// Validate the parts that check themselves before changing anything.
		Vdp vdpCheck;
		vdpCheck.SetVideoStandard(m_Standard);
		ControllerPorts controllersCheck;
		if (!vdpCheck.Deserialize(vdp) || !controllersCheck.Deserialize(controllers))
			return false;

		bool vdpLoaded = m_Vdp.Deserialize(vdp);
		bool controllersLoaded = m_Controllers.Deserialize(controllers);
		SS_CORE_ASSERT(vdpLoaded && controllersLoaded);
		(void)vdpLoaded;
		(void)controllersLoaded;
		m_M68000.SetState(m68k);
		m_Z80.SetState(z80);
		m_Z80.SetInterruptLine(z80Interrupt);
		std::memcpy(m_WorkRam, workRam.data(), WorkRamSize);
		std::memcpy(m_Z80Ram, z80Ram.data(), Z80RamSize);
		m_SaveRam.SetData(saveRam);
		m_Sound.GetYm2612().SetState(ym);
		m_Sound.GetPsg().SetState(psg);
		m_Z80BusRequested = busRequested;
		m_Z80Reset = z80Reset;
		m_Z80Bank = bank;
		m_Time = time;
		m_M68000Time = m68kTime;
		m_Z80Time = z80Time;
		m_LineStarted = lineStarted;
		m_InHBlank = inHBlank;
		m_FrameCount = frames;
		m_BreakpointHit = false;
		m_ResumeFrom = -1;
		ClearError();
		return true;
	}

}
