#pragma once

#include "Slapshot/MegaDrive/Console.h"
#include "Slapshot/MegaDrive/M68000.h"
#include "Slapshot/MegaDrive/Z80.h"

#include <set>
#include <span>
#include <string>
#include <vector>

namespace Slapshot::MegaDrive {

	// Why RunFrame / Step stopped.
	enum class StopReason : uint8_t
	{
		FrameComplete = 0,
		Breakpoint,
		Stepped,
		Halted
	};

	// A Mega Drive running a cartridge image on the emulated 68000 and Z80.
	//
	// Time advances in slices of a quarter scanline. Within a slice the 68000 runs first, then
	// the Z80; sound chip writes are stamped with the writing CPU's own clock, so their order
	// between the two CPUs is exact to within one slice (about 16 microseconds).
	//
	// Not emulated: the TMSS lock (the VDP is always unlocked), the 68000's stall during VDP DMA,
	// bank-switching cartridge mappers (cartridges up to 4 MB are mapped flat), and the
	// expansion-port add-ons (Mega-CD, 32X).
	class EmulatedConsole : public Console
	{
	public:
		static constexpr uint32_t MaxRomSize = 0x400000;
		static constexpr uint32_t WorkRamSize = 0x10000;
		static constexpr uint32_t Z80RamSize = 0x2000;
		// Where in a line the active display ends and horizontal blanking starts (master clocks).
		static constexpr uint32_t HBlankStart = 2560;
		static constexpr uint32_t SliceClocks = Vdp::MasterClocksPerLine / 4;

		// The ROM is padded to an even size. Check HasFailed() after construction.
		EmulatedConsole(std::vector<uint8_t> rom, VideoStandard standard);
		~EmulatedConsole() override;

		ConsoleKind GetKind() const override { return ConsoleKind::Emulated; }
		void Reset() override;
		// Runs to the end of the current frame, or until a breakpoint is reached.
		void RunFrame() override;
		StopReason GetLastStopReason() const { return m_LastStop; }

		uint8_t ReadWorkRam(uint32_t offset) const override;
		void WriteWorkRam(uint32_t offset, uint8_t value) override;

		// --- Debugging -------------------------------------------------------------------------

		// Executes one 68000 instruction (the rest of the machine keeps pace).
		void StepInstruction();

		void AddBreakpoint(uint32_t address);
		void RemoveBreakpoint(uint32_t address);
		void ClearBreakpoints();
		const std::set<uint32_t>& GetBreakpoints() const { return m_Breakpoints; }

		M68000State GetM68000State() const { return m_M68000.GetState(); }
		void SetM68000State(const M68000State& state) { m_M68000.SetState(state); }
		const Z80State& GetZ80State() const { return m_Z80.GetState(); }
		bool IsZ80Running() const;

		// Reads the 68000's address space without side effects (I/O and VDP ports read as $FF).
		uint8_t Peek8(uint32_t address) const;
		uint16_t Peek16(uint32_t address) const;
		// Writes RAM (68000 work RAM or Z80 RAM) through the 68000's address space; other
		// addresses are ignored. Returns whether the write landed.
		bool Poke8(uint32_t address, uint8_t value);

		std::span<const uint8_t> GetRom() const { return m_Rom; }
		std::span<const uint8_t> GetZ80Ram() const { return { m_Z80Ram, Z80RamSize }; }
		// Master clocks into the current frame.
		uint32_t GetFrameTime() const { return m_Time; }

		// --- Save states -----------------------------------------------------------------------

		// The complete machine state. States are tied to the Slapshot build that wrote them.
		std::vector<uint8_t> SaveState() const;
		// Returns false and leaves the machine untouched when the data is not a valid state for
		// this machine (a different ROM, video standard or build).
		[[nodiscard]] bool LoadState(std::span<const uint8_t> data);

		// The cartridge header's name ($150, overseas title), trimmed.
		std::string GetCartridgeName() const;
	private:
		class CpuBus;
		class SoundCpuBus;
		class DmaBus;

		void PowerOn();
		void Advance(uint32_t target, bool singleStep);
		void RunCpus(uint32_t until, bool singleStep);
		void UpdateInterrupts();

		// 68000 bus
		uint8_t CpuRead8(uint32_t address);
		uint16_t CpuRead16(uint32_t address);
		void CpuWrite8(uint32_t address, uint8_t value);
		void CpuWrite16(uint32_t address, uint16_t value);
		uint8_t ReadZ80Area(uint32_t address);
		void WriteZ80Area(uint32_t address, uint8_t value);
		uint32_t CpuTime() const;

		// Z80 bus
		uint8_t SoundRead(uint16_t address);
		void SoundWrite(uint16_t address, uint8_t value);
		uint32_t SoundTime() const;

		void SetZ80Reset(bool asserted);
	private:
		std::vector<uint8_t> m_Rom;
		uint8_t m_WorkRam[WorkRamSize] = {};
		uint8_t m_Z80Ram[Z80RamSize] = {};
		bool m_SaveRamEnabled = false;

		Scope<CpuBus> m_CpuBus;
		Scope<SoundCpuBus> m_SoundBus;
		Scope<DmaBus> m_DmaBus;
		M68000 m_M68000;
		Z80 m_Z80;

		// Z80 control: bus requested by the 68000, reset line asserted, bank register.
		bool m_Z80BusRequested = false;
		bool m_Z80Reset = true;
		uint32_t m_Z80Bank = 0;

		// Time: master clocks into the frame, and how far each CPU has got.
		uint32_t m_Time = 0;
		int64_t m_M68000Time = 0;
		int64_t m_Z80Time = 0;
		// Cycle counters when the current CPU run started, to stamp writes inside it.
		uint64_t m_M68000RunStartCycles = 0;
		int64_t m_M68000RunStartTime = 0;
		uint64_t m_Z80RunStartCycles = 0;
		int64_t m_Z80RunStartTime = 0;
		bool m_LineStarted = false;
		bool m_InHBlank = false;

		std::set<uint32_t> m_Breakpoints;
		bool m_BreakpointHit = false;
		// The instruction at this address runs once without re-triggering its breakpoint.
		int64_t m_ResumeFrom = -1;
		StopReason m_LastStop = StopReason::FrameComplete;
	};

}
