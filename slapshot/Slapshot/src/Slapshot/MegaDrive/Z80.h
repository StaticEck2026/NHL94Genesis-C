#pragma once

#include "Slapshot/Core/Base.h"

#include <cstdint>

namespace Slapshot::MegaDrive {

	// Everything the Z80 can see outside itself. Addresses and ports are the full 16 bits the CPU
	// drives onto the address bus (for I/O the upper half carries A or B, as on the real chip).
	class Z80Bus
	{
	public:
		virtual ~Z80Bus() = default;

		virtual uint8_t Read(uint16_t address) = 0;
		virtual void Write(uint16_t address, uint8_t value) = 0;

		virtual uint8_t ReadPort(uint16_t port) { (void)port; return 0xFF; }
		virtual void WritePort(uint16_t port, uint8_t value) { (void)port; (void)value; }

		// Data placed on the bus during an interrupt acknowledge (IM 0 / IM 2).
		virtual uint8_t AcknowledgeInterrupt() { return 0xFF; }
	};

	// The complete internal state of the CPU. Restoring a saved copy with Z80::SetState resumes
	// execution exactly (the level of the INT pin is an input and is not part of this state).
	struct Z80State
	{
		// High byte is the first-named register (A, B, D, H), low byte the second (F, C, E, L).
		uint16_t AF = 0xFFFF;
		uint16_t BC = 0xFFFF;
		uint16_t DE = 0xFFFF;
		uint16_t HL = 0xFFFF;

		uint16_t ShadowAF = 0xFFFF;
		uint16_t ShadowBC = 0xFFFF;
		uint16_t ShadowDE = 0xFFFF;
		uint16_t ShadowHL = 0xFFFF;

		uint16_t IX = 0xFFFF;
		uint16_t IY = 0xFFFF;
		uint16_t SP = 0xFFFF;
		uint16_t PC = 0x0000;

		// MEMPTR, the internal 16-bit temporary. Visible through the undocumented flags of
		// BIT n,(HL) and of the repeating block instructions.
		uint16_t WZ = 0x0000;

		uint8_t I = 0x00;
		uint8_t R = 0x00;

		bool IFF1 = false;
		bool IFF2 = false;
		uint8_t InterruptMode = 0;

		// The CPU executed HALT and is idling until an interrupt. PC already points past the HALT.
		bool Halted = false;

		// Set by EI: a maskable interrupt is not accepted until one more instruction has run.
		bool EIPending = false;

		// A DD/FD prefix was consumed that is followed by another prefix byte. The real CPU treats
		// the whole chain as one instruction, so no interrupt (maskable or not) is accepted here.
		bool PrefixPending = false;

		// An NMI edge has been latched and not yet serviced.
		bool NMIPending = false;

		// The previous instruction was LD A,I or LD A,R. NMOS parts clear P/V if an interrupt is
		// accepted directly after one of them.
		bool LoadedIR = false;

		// Copy of F if the previous instruction changed the flags, otherwise 0. SCF and CCF derive
		// their undocumented flag bits 3 and 5 from it (Zilog NMOS behaviour).
		uint8_t Q = 0x00;

		bool operator==(const Z80State&) const = default;
	};

	// Zilog Z80 (NMOS) interpreter: every documented and undocumented instruction, flag-exact
	// including bits 3 and 5, with T-state counts per instruction. Timing granularity is one
	// instruction: bus accesses happen in the right order but are not individually timestamped.
	class Z80
	{
	public:
		explicit Z80(Z80Bus& bus);

		// Power-on / RESET: PC, I, R, the interrupt flip-flops and mode are cleared; the other
		// registers are set to 0xFFFF. The total cycle counter is not affected.
		void Reset();

		// Executes one instruction, or enters a pending interrupt. Returns the T-states consumed.
		// A repeating block instruction (LDIR, ...) executes one iteration per call, and a DD/FD
		// prefix that is followed by another prefix byte counts as an instruction of its own.
		int32_t Step();

		// Runs whole instructions until at least `cycles` T-states have been consumed and returns
		// the number actually consumed (the last instruction may overshoot).
		int32_t Run(int32_t cycles);

		// Level-sensitive maskable interrupt request (the INT pin; true = asserted).
		void SetInterruptLine(bool asserted) { m_InterruptLine = asserted; }
		[[nodiscard]] bool GetInterruptLine() const { return m_InterruptLine; }

		// Edge-triggered non-maskable interrupt: latched until serviced.
		void TriggerNMI() { m_State.NMIPending = true; }

		[[nodiscard]] const Z80State& GetState() const { return m_State; }
		void SetState(const Z80State& state) { m_State = state; }

		// T-states executed since construction.
		[[nodiscard]] uint64_t GetTotalCycles() const { return m_TotalCycles; }
	private:
		// Register halves
		uint8_t A() const { return static_cast<uint8_t>(m_State.AF >> 8); }
		uint8_t F() const { return static_cast<uint8_t>(m_State.AF); }
		uint8_t B() const { return static_cast<uint8_t>(m_State.BC >> 8); }
		uint8_t C() const { return static_cast<uint8_t>(m_State.BC); }
		void SetA(uint8_t value) { m_State.AF = static_cast<uint16_t>((m_State.AF & 0x00FF) | (value << 8)); }
		void SetB(uint8_t value) { m_State.BC = static_cast<uint16_t>((m_State.BC & 0x00FF) | (value << 8)); }
		void SetFlags(uint8_t flags);
		uint8_t GetRegister8(uint8_t index, uint16_t hl) const;
		void SetRegister8(uint8_t index, uint16_t& hl, uint8_t value);
		uint16_t& RegisterPair(uint8_t index, uint16_t& hl);
		bool Condition(uint8_t index) const;

		// Bus access; each accounts for the T-states of its machine cycle.
		void Tick(int32_t cycles) { m_Cycles += cycles; }
		void IncrementR() { m_State.R = static_cast<uint8_t>((m_State.R & 0x80) | ((m_State.R + 1) & 0x7F)); }
		uint8_t FetchOpcode();
		uint8_t FetchByte();
		uint16_t FetchWord();
		uint8_t ReadByte(uint16_t address);
		void WriteByte(uint16_t address, uint8_t value);
		uint16_t ReadWord(uint16_t address);
		void WriteWord(uint16_t address, uint16_t value);
		void Push(uint16_t value);
		uint16_t Pop();
		uint8_t ReadPort(uint16_t port);
		void WritePort(uint16_t port, uint8_t value);
		uint16_t OperandAddress(uint16_t hl, bool indexed);

		// Arithmetic and logic
		void Add8(uint8_t value, uint8_t carry);
		void Sub8(uint8_t value, uint8_t carry);
		void Compare8(uint8_t value);
		void And8(uint8_t value);
		void Xor8(uint8_t value);
		void Or8(uint8_t value);
		void Alu8(uint8_t operation, uint8_t value);
		uint8_t Inc8(uint8_t value);
		uint8_t Dec8(uint8_t value);
		void Add16(uint16_t& target, uint16_t value);
		void Adc16(uint16_t value);
		void Sbc16(uint16_t value);
		void Daa();
		uint8_t Shift(uint8_t operation, uint8_t value);
		void TestBit(uint8_t bit, uint8_t value, uint8_t undocumentedSource);
		void SetInputFlags(uint8_t value);

		// Control flow
		void JumpRelative(bool taken);
		void Call(bool taken);
		void Return();
		void Restart(uint16_t address);

		// Decoders, one per opcode table
		void Execute(uint8_t opcode, uint16_t& hl, bool indexed);
		void ExecuteIndexPrefix(uint16_t& index);
		void ExecuteCB();
		void ExecuteIndexedCB(uint16_t index);
		void ExecuteED();
		void BlockLoad(int32_t direction, bool repeat);
		void BlockCompare(int32_t direction, bool repeat);
		void BlockInput(int32_t direction, bool repeat);
		void BlockOutput(int32_t direction, bool repeat);
		void SetBlockIOFlags(uint8_t value, uint32_t sum, bool repeating);

		void ServiceNMI();
		void ServiceInterrupt();
	private:
		Z80Bus& m_Bus;
		Z80State m_State;
		bool m_InterruptLine = false;
		// T-states of the instruction being executed, and Q as the previous instruction left it.
		int32_t m_Cycles = 0;
		uint8_t m_PreviousQ = 0;
		uint64_t m_TotalCycles = 0;
	};

}
