#include "Slapshot/MegaDrive/M68000.h"

#include <utility>

namespace Slapshot::MegaDrive {

	namespace {
		constexpr uint16_t c_SrImplementedBits = 0xA71F;
		constexpr uint16_t c_SrSupervisor = 0x2000;
		constexpr uint16_t c_SrTrace = 0x8000;

		constexpr uint32_t c_VectorBusError = 2;
		constexpr uint32_t c_VectorAddressError = 3;
		constexpr uint32_t c_VectorTrace = 9;

		// Dispatch table indices. The order must match s_Handlers.
		enum class OpId : uint8_t
		{
			Illegal, LineA, LineF, Immediate, ImmediateToCcr, ImmediateToSr, BitDynamic, BitStatic, Movep,
			Move, MoveA, Unary, MoveFromSr, MoveToCcr, MoveToSr, Nbcd, Pea, Swap, Ext, MovemToMemory,
			MovemToRegisters, Tst, Tas, Trap, Link, Unlk, MoveUsp, Reset, Nop, Stop, Rte, Rts, Trapv, Rtr,
			Jsr, Jmp, Chk, Lea, AddqSubq, Scc, Dbcc, Bcc, Bsr, Moveq, AluToRegister, AluToMemory,
			AddressArithmetic, AddxSubx, Cmpm, AbcdSbcd, Divu, Divs, Mulu, Muls, Exg, ShiftRegister,
			ShiftMemory
		};

		// Addressing mode categories as bit sets over: Dn, An, (An), (An)+, -(An), d16(An),
		// d8(An,Xn), abs.w, abs.l, d16(PC), d8(PC,Xn), #imm.
		constexpr uint32_t c_EaAll = 0xFFF;
		constexpr uint32_t c_EaAddressRegister = 0x002;
		constexpr uint32_t c_EaPostIncrement = 0x008;
		constexpr uint32_t c_EaPreDecrement = 0x010;
		constexpr uint32_t c_EaImmediate = 0x800;
		constexpr uint32_t c_EaData = c_EaAll & ~c_EaAddressRegister;
		constexpr uint32_t c_EaDataAlterable = 0x1FD;
		constexpr uint32_t c_EaMemoryAlterable = 0x1FC;
		constexpr uint32_t c_EaAlterable = 0x1FF;
		constexpr uint32_t c_EaControl = 0x7E4;
		constexpr uint32_t c_EaControlAlterable = 0x1E4;

		constexpr bool EaValid(uint32_t mode, uint32_t reg, uint32_t allowed)
		{
			const uint32_t index = mode < 7 ? mode : 7 + reg;
			return index < 12 && ((allowed >> index) & 1) != 0;
		}

		OpId Decode(uint32_t opcode)
		{
			using enum OpId;
			const uint32_t mode = (opcode >> 3) & 7;
			const uint32_t reg = opcode & 7;
			const uint32_t size = (opcode >> 6) & 3;
			const bool bit8 = (opcode & 0x100) != 0;
			const auto ea = [mode, reg](uint32_t allowed) { return EaValid(mode, reg, allowed); };
			// Byte operations cannot use an address register as the source.
			const uint32_t sourceForSize = size == 0 ? c_EaData : c_EaAll;

			switch (opcode >> 12)
			{
				case 0x0:
				{
					if (bit8)
					{
						if (mode == 1)
							return Movep;
						// BTST may read any data operand; the others write it back.
						return ea(size == 0 ? c_EaData : c_EaDataAlterable) ? BitDynamic : Illegal;
					}
					switch ((opcode >> 9) & 7)
					{
						case 0: case 1: case 5:
							if ((opcode & 0xFF) == 0x3C)
								return ImmediateToCcr;
							if ((opcode & 0xFF) == 0x7C)
								return ImmediateToSr;
							[[fallthrough]];
						case 2: case 3: case 6:
							return size != 3 && ea(c_EaDataAlterable) ? Immediate : Illegal;
						case 4:
							return ea(size == 0 ? (c_EaData & ~c_EaImmediate) : c_EaDataAlterable) ? BitStatic : Illegal;
						default:
							return Illegal;
					}
				}
				case 0x1: case 0x2: case 0x3:
				{
					const bool byte = (opcode >> 12) == 1;
					const uint32_t destMode = (opcode >> 6) & 7;
					const uint32_t destReg = (opcode >> 9) & 7;
					if (!ea(byte ? c_EaData : c_EaAll))
						return Illegal;
					if (destMode == 1)
						return byte ? Illegal : MoveA;
					return EaValid(destMode, destReg, c_EaDataAlterable) ? Move : Illegal;
				}
				case 0x4:
				{
					if (bit8)
					{
						if (size == 2)
							return ea(c_EaData) ? Chk : Illegal;
						if (size == 3)
							return ea(c_EaControl) ? Lea : Illegal;
						return Illegal;
					}
					switch ((opcode >> 9) & 7)
					{
						case 0:
							if (!ea(c_EaDataAlterable))
								return Illegal;
							return size == 3 ? MoveFromSr : Unary;
						case 1:
							return size != 3 && ea(c_EaDataAlterable) ? Unary : Illegal;
						case 2:
							if (size == 3)
								return ea(c_EaData) ? MoveToCcr : Illegal;
							return ea(c_EaDataAlterable) ? Unary : Illegal;
						case 3:
							if (size == 3)
								return ea(c_EaData) ? MoveToSr : Illegal;
							return ea(c_EaDataAlterable) ? Unary : Illegal;
						case 4:
							if (size == 0)
								return ea(c_EaDataAlterable) ? Nbcd : Illegal;
							if (size == 1)
							{
								if (mode == 0)
									return Swap;
								return ea(c_EaControl) ? Pea : Illegal;
							}
							if (mode == 0)
								return Ext;
							return ea(c_EaControlAlterable | c_EaPreDecrement) ? MovemToMemory : Illegal;
						case 5:
							if (opcode == 0x4AFC || !ea(c_EaDataAlterable))
								return Illegal;
							return size == 3 ? Tas : Tst;
						case 6:
							return size >= 2 && ea(c_EaControl | c_EaPostIncrement) ? MovemToRegisters : Illegal;
						default:
							break;
					}
					if (size == 2)
						return ea(c_EaControl) ? Jsr : Illegal;
					if (size == 3)
						return ea(c_EaControl) ? Jmp : Illegal;
					if (size == 0)
						return Illegal;
					switch (mode)
					{
						case 0: case 1: return Trap;
						case 2: return Link;
						case 3: return Unlk;
						case 4: case 5: return MoveUsp;
						case 6:
							switch (reg)
							{
								case 0: return Reset;
								case 1: return Nop;
								case 2: return Stop;
								case 3: return Rte;
								case 5: return Rts;
								case 6: return Trapv;
								case 7: return Rtr;
								default: return Illegal;
							}
						default:
							return Illegal;
					}
				}
				case 0x5:
					if (size == 3)
					{
						if (mode == 1)
							return Dbcc;
						return ea(c_EaDataAlterable) ? Scc : Illegal;
					}
					return ea(size == 0 ? c_EaDataAlterable : c_EaAlterable) ? AddqSubq : Illegal;
				case 0x6:
					return ((opcode >> 8) & 0xF) == 1 ? Bsr : Bcc;
				case 0x7:
					return bit8 ? Illegal : Moveq;
				case 0x8:
					if (size == 3)
					{
						if (!ea(c_EaData))
							return Illegal;
						return bit8 ? Divs : Divu;
					}
					if (bit8)
					{
						if (mode < 2)
							return size == 0 ? AbcdSbcd : Illegal;
						return ea(c_EaMemoryAlterable) ? AluToMemory : Illegal;
					}
					return ea(c_EaData) ? AluToRegister : Illegal;
				case 0x9: case 0xD:
					if (size == 3)
						return ea(c_EaAll) ? AddressArithmetic : Illegal;
					if (bit8)
					{
						if (mode < 2)
							return AddxSubx;
						return ea(c_EaMemoryAlterable) ? AluToMemory : Illegal;
					}
					return ea(sourceForSize) ? AluToRegister : Illegal;
				case 0xA:
					return LineA;
				case 0xB:
					if (size == 3)
						return ea(c_EaAll) ? AddressArithmetic : Illegal;
					if (bit8)
					{
						if (mode == 1)
							return Cmpm;
						return ea(c_EaDataAlterable) ? AluToMemory : Illegal;
					}
					return ea(sourceForSize) ? AluToRegister : Illegal;
				case 0xC:
					if (size == 3)
					{
						if (!ea(c_EaData))
							return Illegal;
						return bit8 ? Muls : Mulu;
					}
					if (bit8)
					{
						if (mode < 2)
						{
							if (size == 0)
								return AbcdSbcd;
							// EXG: Dx,Dy and Ax,Ay under size 1, Dx,Ay under size 2.
							if (size == 1 || mode == 1)
								return Exg;
							return Illegal;
						}
						return ea(c_EaMemoryAlterable) ? AluToMemory : Illegal;
					}
					return ea(c_EaData) ? AluToRegister : Illegal;
				case 0xE:
					if (size == 3)
						return (opcode & 0x800) == 0 && ea(c_EaMemoryAlterable) ? ShiftMemory : Illegal;
					return ShiftRegister;
				default:
					return LineF;
			}
		}
	}

	const M68000::Handler M68000::s_Handlers[] =
	{
		&M68000::OpIllegal, &M68000::OpLineA, &M68000::OpLineF, &M68000::OpImmediate, &M68000::OpImmediateToCcr,
		&M68000::OpImmediateToSr, &M68000::OpBitDynamic, &M68000::OpBitStatic, &M68000::OpMovep,
		&M68000::OpMove, &M68000::OpMoveA, &M68000::OpUnary, &M68000::OpMoveFromSr, &M68000::OpMoveToCcr,
		&M68000::OpMoveToSr, &M68000::OpNbcd, &M68000::OpPea, &M68000::OpSwap, &M68000::OpExt,
		&M68000::OpMovemToMemory, &M68000::OpMovemToRegisters, &M68000::OpTst, &M68000::OpTas, &M68000::OpTrap,
		&M68000::OpLink, &M68000::OpUnlk, &M68000::OpMoveUsp, &M68000::OpReset, &M68000::OpNop, &M68000::OpStop,
		&M68000::OpRte, &M68000::OpRts, &M68000::OpTrapv, &M68000::OpRtr, &M68000::OpJsr, &M68000::OpJmp,
		&M68000::OpChk, &M68000::OpLea, &M68000::OpAddqSubq, &M68000::OpScc, &M68000::OpDbcc, &M68000::OpBcc,
		&M68000::OpBsr, &M68000::OpMoveq, &M68000::OpAluToRegister, &M68000::OpAluToMemory,
		&M68000::OpAddressArithmetic, &M68000::OpAddxSubx, &M68000::OpCmpm, &M68000::OpAbcdSbcd, &M68000::OpDivu,
		&M68000::OpDivs, &M68000::OpMulu, &M68000::OpMuls, &M68000::OpExg, &M68000::OpShiftRegister,
		&M68000::OpShiftMemory
	};

	uint8_t M68000::DecodeOpcode(uint32_t opcode)
	{
		return static_cast<uint8_t>(Decode(opcode));
	}

	const std::array<uint8_t, 65536>& M68000::GetDecodeTable()
	{
		// Built once, on first use, then only read; shared by every instance.
		static const std::array<uint8_t, 65536> s_Table = []
		{
			std::array<uint8_t, 65536> table = {};
			for (uint32_t opcode = 0; opcode < 65536; opcode++)
				table[opcode] = DecodeOpcode(opcode);
			return table;
		}();
		return s_Table;
	}

	bool M68000::IsValidOpcode(uint16_t opcode)
	{
		const OpId id = static_cast<OpId>(GetDecodeTable()[opcode]);
		return id != OpId::Illegal && id != OpId::LineA && id != OpId::LineF;
	}

	M68000::M68000(M68000Bus& bus)
		: m_Bus(bus), m_DecodeTable(GetDecodeTable().data())
	{
	}

	void M68000::Reset()
	{
		m_Stopped = false;
		m_Halted = false;
		m_NmiPending = false;
		m_Fault = false;
		SetSR(0x2700);
		A(7) = (static_cast<uint32_t>(m_Bus.Read16(0)) << 16) | m_Bus.Read16(2);
		m_PC = (static_cast<uint32_t>(m_Bus.Read16(4)) << 16) | m_Bus.Read16(6);
	}

	int32_t M68000::Step()
	{
		m_Cycles = 0;

		if (m_Halted) [[unlikely]]
		{
			m_TotalCycles += 4;
			return 4;
		}

		m_SavedR = m_R;
		m_SavedSR = m_SR;
		m_ExceptionTaken = false;

		const uint32_t level = m_InterruptLevel;
		if (m_NmiPending || (level < 7 && level > ((m_SR >> 8) & 7u))) [[unlikely]]
		{
			ProcessInterrupt(m_NmiPending ? 7 : level);
		}
		else if (m_Stopped) [[unlikely]]
		{
			m_Cycles = 4;
		}
		else
		{
			if (m_HasInstructionHook) [[unlikely]]
				m_InstructionHook(m_PC);

			const bool trace = (m_SR & c_SrTrace) != 0;
			m_InstructionPC = m_PC;
			if (m_PC & 1) [[unlikely]]
			{
				RecordFault(c_VectorAddressError, m_PC, true, true);
			}
			else
			{
				const uint32_t opcode = m_Bus.Read16(m_PC & AddressMask);
				m_PC += 2;
				m_Opcode = opcode;
				(this->*s_Handlers[m_DecodeTable[opcode]])(opcode);
			}

			// Trace is taken after the instruction completes. When the instruction itself raised
			// an exception the trace is dropped; the real chip runs both exception sequences for
			// TRAP, TRAPV, CHK and zero divide, which is not modelled.
			if (trace && !m_ExceptionTaken && !m_Fault) [[unlikely]]
			{
				m_Stopped = false;
				RaiseException(c_VectorTrace, m_PC, 34);
			}
		}

		if (m_Fault) [[unlikely]]
			ProcessFault();

		m_TotalCycles += static_cast<uint64_t>(m_Cycles);
		return m_Cycles;
	}

	int32_t M68000::Run(int32_t cycles)
	{
		int32_t consumed = 0;
		while (consumed < cycles)
		{
			const bool interruptPending = m_NmiPending || (m_InterruptLevel < 7 && m_InterruptLevel > ((m_SR >> 8) & 7u));
			if ((m_Stopped || m_Halted) && !interruptPending)
			{
				// Nothing can change until an input does: idle through the rest of the slice in
				// whole 4-clock steps.
				const int32_t idle = ((cycles - consumed) + 3) & ~3;
				consumed += idle;
				m_TotalCycles += static_cast<uint64_t>(idle);
				break;
			}
			consumed += Step();
		}
		return consumed;
	}

	void M68000::SetInterruptLevel(uint8_t level)
	{
		level &= 7;
		if (level == 7 && m_InterruptLevel != 7)
			m_NmiPending = true;
		m_InterruptLevel = level;
	}

	void M68000::RaiseBusError(uint32_t address, bool isWrite)
	{
		RecordFault(c_VectorBusError, address, !isWrite, false);
	}

	M68000State M68000::GetState() const
	{
		M68000State state;
		for (uint32_t i = 0; i < 8; i++)
		{
			state.D[i] = m_R[i];
			state.A[i] = m_R[8 + i];
		}
		state.PC = m_PC;
		state.SR = m_SR;
		const bool supervisor = (m_SR & c_SrSupervisor) != 0;
		state.USP = supervisor ? m_InactiveSP : m_R[15];
		state.SSP = supervisor ? m_R[15] : m_InactiveSP;
		state.Stopped = m_Stopped;
		state.Halted = m_Halted;
		state.InterruptLevel = m_InterruptLevel;
		state.NmiPending = m_NmiPending;
		state.TotalCycles = m_TotalCycles;
		return state;
	}

	void M68000::SetState(const M68000State& state)
	{
		for (uint32_t i = 0; i < 8; i++)
		{
			m_R[i] = state.D[i];
			m_R[8 + i] = state.A[i];
		}
		m_PC = state.PC;
		m_SR = state.SR & c_SrImplementedBits;
		m_InactiveSP = (m_SR & c_SrSupervisor) ? state.USP : state.SSP;
		m_Stopped = state.Stopped;
		m_Halted = state.Halted;
		m_InterruptLevel = state.InterruptLevel & 7;
		m_NmiPending = state.NmiPending;
		m_TotalCycles = state.TotalCycles;
		m_Fault = false;
	}

	void M68000::SetInstructionHook(InstructionHook hook)
	{
		m_InstructionHook = std::move(hook);
		m_HasInstructionHook = static_cast<bool>(m_InstructionHook);
	}

	void M68000::SetSR(uint16_t value)
	{
		value &= c_SrImplementedBits;
		if ((value ^ m_SR) & c_SrSupervisor)
			std::swap(m_R[15], m_InactiveSP);
		m_SR = value;
	}

	void M68000::RecordFault(uint32_t vector, uint32_t address, bool isRead, bool isProgram)
	{
		if (m_Fault)
			return;
		m_Fault = true;
		m_FaultVector = vector;
		m_FaultAddress = address;
		m_FaultPC = m_PC;
		// Low five bits of the first word of the group 0 frame: R/W, I/N and the function code.
		uint32_t status = isProgram ? 2u : 1u;
		if (m_SR & c_SrSupervisor)
			status |= 4;
		if (m_ExceptionTaken)
			status |= 8;
		if (isRead)
			status |= 0x10;
		m_FaultStatus = status;
	}

}
