#pragma once

#include "Slapshot/Core/Base.h"

#include <array>
#include <cstdint>
#include <functional>

namespace Slapshot::MegaDrive {

	// Everything the 68000 can see outside itself. Addresses are already masked to the 24 bits the
	// CPU drives onto its address bus; word accesses are always to even addresses.
	class M68000Bus
	{
	public:
		// Returned by AcknowledgeInterrupt when the device asserts /VPA instead of supplying a vector.
		static constexpr uint8_t AutoVector = 0xFF;

		virtual ~M68000Bus() = default;

		virtual uint8_t Read8(uint32_t address) = 0;
		virtual uint16_t Read16(uint32_t address) = 0;
		virtual void Write8(uint32_t address, uint8_t value) = 0;
		virtual void Write16(uint32_t address, uint16_t value) = 0;

		// Interrupt acknowledge cycle. Return the vector number, or AutoVector.
		virtual uint8_t AcknowledgeInterrupt(uint8_t level) { (void)level; return AutoVector; }

		// The RESET instruction asserts the /RESET line for 124 clocks; external devices reset.
		virtual void OnResetInstruction() {}

		// TAS uses an indivisible read-modify-write bus cycle. Some boards (the Mega Drive is the
		// well-known one) do not support it and the write half never reaches memory; such a bus
		// returns false here. Flags are set from the value read either way.
		virtual bool IsTasWriteEnabled() const { return true; }
	};

	// The complete programmer-visible state of the CPU. A[7] is the active stack pointer (SSP when
	// the S bit of SR is set, otherwise USP); USP and SSP hold both. SetState takes A[7] as the
	// active pointer and the other one from USP or SSP.
	struct M68000State
	{
		uint32_t D[8] = {};
		uint32_t A[8] = {};
		uint32_t PC = 0;
		uint16_t SR = 0x2700;
		uint32_t USP = 0;
		uint32_t SSP = 0;
		bool Stopped = false;
		bool Halted = false;
		// Level currently driven on the IPL lines (an input, kept here so a restored machine
		// does not see a spurious level 7 edge).
		uint8_t InterruptLevel = 0;
		// A level 7 edge has been latched and not yet serviced.
		bool NmiPending = false;
		uint64_t TotalCycles = 0;

		bool operator==(const M68000State&) const = default;
	};

	// Motorola MC68000. Instruction-level emulation: every instruction, exception and interrupt
	// entry reports the documented total clock count, but the bus cycles inside an instruction are
	// not spread over time and the two-word prefetch queue is not modelled.
	class M68000
	{
	public:
		using InstructionHook = std::function<void(uint32_t pc)>;

		static constexpr uint32_t AddressMask = 0x00FFFFFF;

		explicit M68000(M68000Bus& bus);

		// Loads SSP and PC from vectors 0 and 1, sets SR to 0x2700 and leaves the stopped and
		// halted states. Data and address registers are not changed (as on the real chip).
		void Reset();

		// Executes one instruction, or one interrupt entry, and returns the clocks it took. An
		// exception raised by the instruction, including trace, is part of the same step.
		// A stopped or halted CPU idles for 4 clocks.
		int32_t Step();

		// Runs until at least `cycles` clocks have been consumed and returns the clocks consumed.
		int32_t Run(int32_t cycles);

		// Drives the IPL lines (0..7). Levels 1..6 are level sensitive and are taken while they
		// exceed the mask in SR; level 7 is non-maskable and edge triggered.
		void SetInterruptLevel(uint8_t level);

		// For the bus: call from inside a Read/Write callback to assert /BERR for that access.
		// The instruction is abandoned and a bus error exception (vector 2) is taken.
		void RaiseBusError(uint32_t address, bool isWrite);

		[[nodiscard]] M68000State GetState() const;
		void SetState(const M68000State& state);

		[[nodiscard]] uint64_t GetTotalCycles() const { return m_TotalCycles; }
		[[nodiscard]] uint32_t GetPC() const { return m_PC; }
		[[nodiscard]] bool IsStopped() const { return m_Stopped; }
		[[nodiscard]] bool IsHalted() const { return m_Halted; }

		// Called with the address of every instruction just before it executes (not for interrupt
		// entries or while stopped). Pass an empty function to remove it.
		void SetInstructionHook(InstructionHook hook);

		// True when the word is the first word of an MC68000 instruction (line A and line F
		// opcodes and everything else that takes the illegal instruction vectors are not).
		[[nodiscard]] static bool IsValidOpcode(uint16_t opcode);

	private:
		using Handler = void (M68000::*)(uint32_t opcode);

		static const std::array<uint8_t, 65536>& GetDecodeTable();
		static uint8_t DecodeOpcode(uint32_t opcode);
		static const Handler s_Handlers[];

		// Register access
		uint32_t& D(uint32_t index) { return m_R[index]; }
		uint32_t& A(uint32_t index) { return m_R[8 + index]; }
		void SetD(uint32_t index, uint32_t size, uint32_t value);
		void SetSR(uint16_t value);
		void SetCcr(uint32_t value) { m_SR = static_cast<uint16_t>((m_SR & 0xFF00) | (value & 0x1F)); }

		// Bus access
		uint32_t Read8(uint32_t address);
		uint32_t Read16(uint32_t address);
		uint32_t Read32(uint32_t address);
		void Write8(uint32_t address, uint32_t value);
		void Write16(uint32_t address, uint32_t value);
		void Write32(uint32_t address, uint32_t value);
		uint32_t ReadMemory(uint32_t address, uint32_t size);
		void WriteMemory(uint32_t address, uint32_t size, uint32_t value);
		uint32_t Fetch16();
		uint32_t Fetch32();
		void Push16(uint32_t value);
		void Push32(uint32_t value);
		uint32_t Pop16();
		uint32_t Pop32();
		void RecordFault(uint32_t vector, uint32_t address, bool isRead, bool isProgram);

		// Effective addresses
		uint32_t IndexedAddress(uint32_t base);
		uint32_t ComputeEa(uint32_t mode, uint32_t reg, uint32_t size);
		uint32_t ReadEa(uint32_t mode, uint32_t reg, uint32_t size);
		uint32_t LoadOperand(uint32_t mode, uint32_t reg, uint32_t size);
		void StoreOperand(uint32_t mode, uint32_t reg, uint32_t size, uint32_t value);

		// Arithmetic helpers
		bool TestCondition(uint32_t condition) const;
		void SetLogicFlags(uint32_t result, uint32_t size);
		uint32_t AddWithFlags(uint32_t source, uint32_t dest, uint32_t extend, uint32_t size, bool stickyZero);
		uint32_t SubWithFlags(uint32_t source, uint32_t dest, uint32_t extend, uint32_t size, bool setExtend, bool stickyZero);
		uint32_t AddBcd(uint32_t source, uint32_t dest);
		uint32_t SubBcd(uint32_t source, uint32_t dest);
		uint32_t Shift(uint32_t kind, bool left, uint32_t size, uint32_t value, uint32_t count);
		void BitOperation(uint32_t opcode, uint32_t bit, int32_t extraCycles);

		// Exceptions
		void RaiseException(uint32_t vector, uint32_t returnPC, int32_t cycles);
		bool RequirePrivilege();
		void ProcessInterrupt(uint32_t level);
		void ProcessFault();

		// Instruction handlers
		void OpIllegal(uint32_t opcode);
		void OpLineA(uint32_t opcode);
		void OpLineF(uint32_t opcode);
		void OpImmediate(uint32_t opcode);
		void OpImmediateToCcr(uint32_t opcode);
		void OpImmediateToSr(uint32_t opcode);
		void OpBitDynamic(uint32_t opcode);
		void OpBitStatic(uint32_t opcode);
		void OpMovep(uint32_t opcode);
		void OpMove(uint32_t opcode);
		void OpMoveA(uint32_t opcode);
		void OpUnary(uint32_t opcode);
		void OpMoveFromSr(uint32_t opcode);
		void OpMoveToCcr(uint32_t opcode);
		void OpMoveToSr(uint32_t opcode);
		void OpNbcd(uint32_t opcode);
		void OpPea(uint32_t opcode);
		void OpSwap(uint32_t opcode);
		void OpExt(uint32_t opcode);
		void OpMovemToMemory(uint32_t opcode);
		void OpMovemToRegisters(uint32_t opcode);
		void OpTst(uint32_t opcode);
		void OpTas(uint32_t opcode);
		void OpTrap(uint32_t opcode);
		void OpLink(uint32_t opcode);
		void OpUnlk(uint32_t opcode);
		void OpMoveUsp(uint32_t opcode);
		void OpReset(uint32_t opcode);
		void OpNop(uint32_t opcode);
		void OpStop(uint32_t opcode);
		void OpRte(uint32_t opcode);
		void OpRts(uint32_t opcode);
		void OpTrapv(uint32_t opcode);
		void OpRtr(uint32_t opcode);
		void OpJsr(uint32_t opcode);
		void OpJmp(uint32_t opcode);
		void OpChk(uint32_t opcode);
		void OpLea(uint32_t opcode);
		void OpAddqSubq(uint32_t opcode);
		void OpScc(uint32_t opcode);
		void OpDbcc(uint32_t opcode);
		void OpBcc(uint32_t opcode);
		void OpBsr(uint32_t opcode);
		void OpMoveq(uint32_t opcode);
		void OpAluToRegister(uint32_t opcode);
		void OpAluToMemory(uint32_t opcode);
		void OpAddressArithmetic(uint32_t opcode);
		void OpAddxSubx(uint32_t opcode);
		void OpCmpm(uint32_t opcode);
		void OpAbcdSbcd(uint32_t opcode);
		void OpDivu(uint32_t opcode);
		void OpDivs(uint32_t opcode);
		void OpMulu(uint32_t opcode);
		void OpMuls(uint32_t opcode);
		void OpExg(uint32_t opcode);
		void OpShiftRegister(uint32_t opcode);
		void OpShiftMemory(uint32_t opcode);

	private:
		M68000Bus& m_Bus;
		const uint8_t* m_DecodeTable = nullptr;

		// D0-D7 then A0-A7, so an index register field (0..15) addresses the array directly.
		std::array<uint32_t, 16> m_R = {};
		uint32_t m_PC = 0;
		// USP while in supervisor mode, SSP while in user mode.
		uint32_t m_InactiveSP = 0;
		uint16_t m_SR = 0x2700;
		bool m_Stopped = false;
		bool m_Halted = false;
		uint8_t m_InterruptLevel = 0;
		bool m_NmiPending = false;

		int32_t m_Cycles = 0;
		uint64_t m_TotalCycles = 0;

		// Per-instruction working state
		uint32_t m_InstructionPC = 0;
		uint32_t m_Opcode = 0;
		uint32_t m_OperandAddress = 0;
		bool m_ExceptionTaken = false;

		// A bus or address error recorded during the current step. While it is set no further
		// bus cycles run; Step turns it into the group 0 exception.
		bool m_Fault = false;
		uint32_t m_FaultVector = 0;
		uint32_t m_FaultAddress = 0;
		uint32_t m_FaultPC = 0;
		uint32_t m_FaultStatus = 0;
		std::array<uint32_t, 16> m_SavedR = {};
		uint16_t m_SavedSR = 0;

		InstructionHook m_InstructionHook;
		bool m_HasInstructionHook = false;
	};

}
