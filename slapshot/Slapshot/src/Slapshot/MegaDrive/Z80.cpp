#include "Slapshot/MegaDrive/Z80.h"

#include <array>
#include <utility>

namespace Slapshot::MegaDrive {

	namespace {
		constexpr uint8_t c_FlagC = 0x01;	// carry
		constexpr uint8_t c_FlagN = 0x02;	// add/subtract
		constexpr uint8_t c_FlagPV = 0x04;	// parity/overflow
		constexpr uint8_t c_FlagX = 0x08;	// undocumented, copy of bit 3
		constexpr uint8_t c_FlagH = 0x10;	// half carry
		constexpr uint8_t c_FlagY = 0x20;	// undocumented, copy of bit 5
		constexpr uint8_t c_FlagZ = 0x40;	// zero
		constexpr uint8_t c_FlagS = 0x80;	// sign
		constexpr uint8_t c_FlagXY = c_FlagX | c_FlagY;

		constexpr bool EvenParity(uint8_t value)
		{
			value = static_cast<uint8_t>(value ^ (value >> 4));
			value = static_cast<uint8_t>(value ^ (value >> 2));
			value = static_cast<uint8_t>(value ^ (value >> 1));
			return (value & 1) == 0;
		}

		// S, Z and the undocumented X/Y bits of a result; the second table adds parity.
		constexpr std::array<uint8_t, 256> BuildFlagTable(bool withParity)
		{
			std::array<uint8_t, 256> table{};
			for (uint32_t i = 0; i < 256; i++)
			{
				uint8_t flags = static_cast<uint8_t>(i & (c_FlagS | c_FlagXY));
				if (i == 0)
					flags |= c_FlagZ;
				if (withParity && EvenParity(static_cast<uint8_t>(i)))
					flags |= c_FlagPV;
				table[i] = flags;
			}
			return table;
		}

		constexpr std::array<uint8_t, 256> c_SZXY = BuildFlagTable(false);
		constexpr std::array<uint8_t, 256> c_SZXYP = BuildFlagTable(true);

		constexpr uint8_t High(uint16_t value) { return static_cast<uint8_t>(value >> 8); }
		constexpr uint8_t Low(uint16_t value) { return static_cast<uint8_t>(value); }
		constexpr uint16_t Word(uint8_t high, uint8_t low) { return static_cast<uint16_t>((high << 8) | low); }
	}

	Z80::Z80(Z80Bus& bus)
		: m_Bus(bus)
	{
		Reset();
	}

	void Z80::Reset()
	{
		m_State = Z80State();
		m_InterruptLine = false;
		m_Cycles = 0;
		m_PreviousQ = 0;
	}

	int32_t Z80::Step()
	{
		m_Cycles = 0;

		const bool acceptNMI = m_State.NMIPending && !m_State.PrefixPending;
		const bool acceptInterrupt = m_InterruptLine && m_State.IFF1 && !m_State.EIPending && !m_State.PrefixPending;
		const bool loadedIR = m_State.LoadedIR;
		m_State.EIPending = false;
		m_State.PrefixPending = false;
		m_State.LoadedIR = false;

		if (acceptNMI || acceptInterrupt)
		{
			// NMOS quirk: LD A,I / LD A,R copy IFF2 into P/V late enough that an interrupt accepted
			// straight after the instruction has already cleared it.
			if (loadedIR)
				m_State.AF &= static_cast<uint16_t>(~c_FlagPV);
			m_State.Q = 0;
			m_State.Halted = false;
			if (acceptNMI)
				ServiceNMI();
			else
				ServiceInterrupt();
		}
		else if (m_State.Halted)
		{
			// A halted CPU keeps running M1 cycles (refreshing memory) and discards what it
			// fetches. The discarded bus read is not performed here.
			IncrementR();
			Tick(4);
		}
		else
		{
			m_PreviousQ = m_State.Q;
			m_State.Q = 0;
			Execute(FetchOpcode(), m_State.HL, false);
		}

		m_TotalCycles += static_cast<uint64_t>(m_Cycles);
		return m_Cycles;
	}

	int32_t Z80::Run(int32_t cycles)
	{
		int32_t consumed = 0;
		while (consumed < cycles)
		{
			const bool interruptible = m_State.NMIPending || (m_InterruptLine && m_State.IFF1);
			if (m_State.Halted && !interruptible)
			{
				// Nothing can change until the caller raises an interrupt: burn the remaining time
				// as the 4 T-state NOPs the halted CPU executes.
				const int32_t nops = (cycles - consumed + 3) / 4;
				m_State.R = static_cast<uint8_t>((m_State.R & 0x80) | ((m_State.R + nops) & 0x7F));
				m_State.EIPending = false;
				m_State.LoadedIR = false;
				m_TotalCycles += static_cast<uint64_t>(nops) * 4;
				consumed += nops * 4;
				break;
			}
			consumed += Step();
		}
		return consumed;
	}

	void Z80::ServiceNMI()
	{
		m_State.NMIPending = false;
		// IFF2 keeps the pre-NMI interrupt enable so RETN can restore it.
		m_State.IFF1 = false;
		IncrementR();
		Tick(5);
		Push(m_State.PC);
		m_State.PC = 0x0066;
		m_State.WZ = m_State.PC;
	}

	void Z80::ServiceInterrupt()
	{
		m_State.IFF1 = false;
		m_State.IFF2 = false;
		IncrementR();

		switch (m_State.InterruptMode)
		{
			case 0:
			{
				// The interrupting device supplies an instruction. The acknowledge cycle is an
				// opcode fetch stretched by two wait states. Only the first byte comes from the
				// device here; any operand bytes are read from memory at PC, which is exact for
				// the single-byte RST instructions real hardware uses (a floating bus reads 0xFF,
				// RST 38h).
				const uint8_t opcode = m_Bus.AcknowledgeInterrupt();
				Tick(6);
				Execute(opcode, m_State.HL, false);
				break;
			}
			case 1:
			{
				Tick(7);
				Push(m_State.PC);
				m_State.PC = 0x0038;
				m_State.WZ = m_State.PC;
				break;
			}
			default:
			{
				const uint8_t vector = m_Bus.AcknowledgeInterrupt();
				Tick(7);
				Push(m_State.PC);
				m_State.PC = ReadWord(Word(m_State.I, vector));
				m_State.WZ = m_State.PC;
				break;
			}
		}
	}

	// --- Registers ---------------------------------------------------------------------------

	void Z80::SetFlags(uint8_t flags)
	{
		m_State.AF = static_cast<uint16_t>((m_State.AF & 0xFF00) | flags);
		m_State.Q = flags;
	}

	// `hl` is HL, IX or IY: with a DD/FD prefix, H and L name the halves of the index register.
	uint8_t Z80::GetRegister8(uint8_t index, uint16_t hl) const
	{
		switch (index)
		{
			case 0: return High(m_State.BC);
			case 1: return Low(m_State.BC);
			case 2: return High(m_State.DE);
			case 3: return Low(m_State.DE);
			case 4: return High(hl);
			case 5: return Low(hl);
			default: return High(m_State.AF);
		}
	}

	void Z80::SetRegister8(uint8_t index, uint16_t& hl, uint8_t value)
	{
		switch (index)
		{
			case 0: m_State.BC = Word(value, Low(m_State.BC)); break;
			case 1: m_State.BC = Word(High(m_State.BC), value); break;
			case 2: m_State.DE = Word(value, Low(m_State.DE)); break;
			case 3: m_State.DE = Word(High(m_State.DE), value); break;
			case 4: hl = Word(value, Low(hl)); break;
			case 5: hl = Word(High(hl), value); break;
			default: m_State.AF = Word(value, Low(m_State.AF)); break;
		}
	}

	uint16_t& Z80::RegisterPair(uint8_t index, uint16_t& hl)
	{
		switch (index)
		{
			case 0: return m_State.BC;
			case 1: return m_State.DE;
			case 2: return hl;
			default: return m_State.SP;
		}
	}

	bool Z80::Condition(uint8_t index) const
	{
		const uint8_t flags = F();
		switch (index)
		{
			case 0: return !(flags & c_FlagZ);
			case 1: return (flags & c_FlagZ) != 0;
			case 2: return !(flags & c_FlagC);
			case 3: return (flags & c_FlagC) != 0;
			case 4: return !(flags & c_FlagPV);
			case 5: return (flags & c_FlagPV) != 0;
			case 6: return !(flags & c_FlagS);
			default: return (flags & c_FlagS) != 0;
		}
	}

	// --- Bus ---------------------------------------------------------------------------------

	uint8_t Z80::FetchOpcode()
	{
		const uint8_t opcode = m_Bus.Read(m_State.PC++);
		IncrementR();
		Tick(4);
		return opcode;
	}

	uint8_t Z80::FetchByte()
	{
		Tick(3);
		return m_Bus.Read(m_State.PC++);
	}

	uint16_t Z80::FetchWord()
	{
		const uint8_t low = FetchByte();
		const uint8_t high = FetchByte();
		return Word(high, low);
	}

	uint8_t Z80::ReadByte(uint16_t address)
	{
		Tick(3);
		return m_Bus.Read(address);
	}

	void Z80::WriteByte(uint16_t address, uint8_t value)
	{
		Tick(3);
		m_Bus.Write(address, value);
	}

	uint16_t Z80::ReadWord(uint16_t address)
	{
		const uint8_t low = ReadByte(address);
		const uint8_t high = ReadByte(static_cast<uint16_t>(address + 1));
		return Word(high, low);
	}

	void Z80::WriteWord(uint16_t address, uint16_t value)
	{
		WriteByte(address, Low(value));
		WriteByte(static_cast<uint16_t>(address + 1), High(value));
	}

	void Z80::Push(uint16_t value)
	{
		WriteByte(--m_State.SP, High(value));
		WriteByte(--m_State.SP, Low(value));
	}

	uint16_t Z80::Pop()
	{
		const uint8_t low = ReadByte(m_State.SP++);
		const uint8_t high = ReadByte(m_State.SP++);
		return Word(high, low);
	}

	uint8_t Z80::ReadPort(uint16_t port)
	{
		Tick(4);
		return m_Bus.ReadPort(port);
	}

	void Z80::WritePort(uint16_t port, uint8_t value)
	{
		Tick(4);
		m_Bus.WritePort(port, value);
	}

	// Address of the (HL) operand, which a DD/FD prefix turns into (IX+d) / (IY+d): the
	// displacement byte follows the opcode and the addition takes five more T-states.
	uint16_t Z80::OperandAddress(uint16_t hl, bool indexed)
	{
		if (!indexed)
			return hl;
		const int8_t displacement = static_cast<int8_t>(FetchByte());
		Tick(5);
		m_State.WZ = static_cast<uint16_t>(hl + displacement);
		return m_State.WZ;
	}

	// --- Arithmetic and logic ----------------------------------------------------------------

	void Z80::Add8(uint8_t value, uint8_t carry)
	{
		const uint32_t a = A();
		const uint32_t result = a + value + carry;
		uint8_t flags = c_SZXY[result & 0xFF];
		flags |= static_cast<uint8_t>((a ^ value ^ result) & c_FlagH);
		flags |= static_cast<uint8_t>((result >> 8) & c_FlagC);
		if (~(a ^ value) & (a ^ result) & 0x80)
			flags |= c_FlagPV;
		SetA(static_cast<uint8_t>(result));
		SetFlags(flags);
	}

	void Z80::Sub8(uint8_t value, uint8_t carry)
	{
		const uint32_t a = A();
		const uint32_t result = a - value - carry;
		uint8_t flags = c_SZXY[result & 0xFF] | c_FlagN;
		flags |= static_cast<uint8_t>((a ^ value ^ result) & c_FlagH);
		flags |= static_cast<uint8_t>((result >> 8) & c_FlagC);
		if ((a ^ value) & (a ^ result) & 0x80)
			flags |= c_FlagPV;
		SetA(static_cast<uint8_t>(result));
		SetFlags(flags);
	}

	void Z80::Compare8(uint8_t value)
	{
		const uint32_t a = A();
		const uint32_t result = a - value;
		// Unlike SUB, the undocumented bits come from the operand, not the result.
		uint8_t flags = static_cast<uint8_t>((c_SZXY[result & 0xFF] & ~c_FlagXY) | (value & c_FlagXY) | c_FlagN);
		flags |= static_cast<uint8_t>((a ^ value ^ result) & c_FlagH);
		flags |= static_cast<uint8_t>((result >> 8) & c_FlagC);
		if ((a ^ value) & (a ^ result) & 0x80)
			flags |= c_FlagPV;
		SetFlags(flags);
	}

	void Z80::And8(uint8_t value)
	{
		SetA(A() & value);
		SetFlags(c_SZXYP[A()] | c_FlagH);
	}

	void Z80::Xor8(uint8_t value)
	{
		SetA(A() ^ value);
		SetFlags(c_SZXYP[A()]);
	}

	void Z80::Or8(uint8_t value)
	{
		SetA(A() | value);
		SetFlags(c_SZXYP[A()]);
	}

	void Z80::Alu8(uint8_t operation, uint8_t value)
	{
		switch (operation)
		{
			case 0: Add8(value, 0); break;
			case 1: Add8(value, F() & c_FlagC); break;
			case 2: Sub8(value, 0); break;
			case 3: Sub8(value, F() & c_FlagC); break;
			case 4: And8(value); break;
			case 5: Xor8(value); break;
			case 6: Or8(value); break;
			default: Compare8(value); break;
		}
	}

	uint8_t Z80::Inc8(uint8_t value)
	{
		const uint8_t result = static_cast<uint8_t>(value + 1);
		uint8_t flags = static_cast<uint8_t>((F() & c_FlagC) | c_SZXY[result]);
		if ((result & 0x0F) == 0x00)
			flags |= c_FlagH;
		if (result == 0x80)
			flags |= c_FlagPV;
		SetFlags(flags);
		return result;
	}

	uint8_t Z80::Dec8(uint8_t value)
	{
		const uint8_t result = static_cast<uint8_t>(value - 1);
		uint8_t flags = static_cast<uint8_t>((F() & c_FlagC) | c_SZXY[result] | c_FlagN);
		if ((result & 0x0F) == 0x0F)
			flags |= c_FlagH;
		if (result == 0x7F)
			flags |= c_FlagPV;
		SetFlags(flags);
		return result;
	}

	void Z80::Add16(uint16_t& target, uint16_t value)
	{
		const uint32_t result = static_cast<uint32_t>(target) + value;
		uint8_t flags = static_cast<uint8_t>(F() & (c_FlagS | c_FlagZ | c_FlagPV));
		flags |= static_cast<uint8_t>(((target ^ value ^ result) >> 8) & c_FlagH);
		flags |= static_cast<uint8_t>((result >> 16) & c_FlagC);
		flags |= static_cast<uint8_t>((result >> 8) & c_FlagXY);
		m_State.WZ = static_cast<uint16_t>(target + 1);
		target = static_cast<uint16_t>(result);
		SetFlags(flags);
		Tick(7);
	}

	void Z80::Adc16(uint16_t value)
	{
		const uint32_t hl = m_State.HL;
		const uint32_t result = hl + value + (F() & c_FlagC);
		uint8_t flags = static_cast<uint8_t>((result >> 8) & (c_FlagS | c_FlagXY));
		if ((result & 0xFFFF) == 0)
			flags |= c_FlagZ;
		flags |= static_cast<uint8_t>(((hl ^ value ^ result) >> 8) & c_FlagH);
		flags |= static_cast<uint8_t>((result >> 16) & c_FlagC);
		if (~(hl ^ value) & (hl ^ result) & 0x8000)
			flags |= c_FlagPV;
		m_State.WZ = static_cast<uint16_t>(hl + 1);
		m_State.HL = static_cast<uint16_t>(result);
		SetFlags(flags);
		Tick(7);
	}

	void Z80::Sbc16(uint16_t value)
	{
		const uint32_t hl = m_State.HL;
		const uint32_t result = hl - value - (F() & c_FlagC);
		uint8_t flags = static_cast<uint8_t>(((result >> 8) & (c_FlagS | c_FlagXY)) | c_FlagN);
		if ((result & 0xFFFF) == 0)
			flags |= c_FlagZ;
		flags |= static_cast<uint8_t>(((hl ^ value ^ result) >> 8) & c_FlagH);
		flags |= static_cast<uint8_t>((result >> 16) & c_FlagC);
		if ((hl ^ value) & (hl ^ result) & 0x8000)
			flags |= c_FlagPV;
		m_State.WZ = static_cast<uint16_t>(hl + 1);
		m_State.HL = static_cast<uint16_t>(result);
		SetFlags(flags);
		Tick(7);
	}

	void Z80::Daa()
	{
		const uint8_t a = A();
		const uint8_t oldFlags = F();
		uint8_t correction = 0;
		uint8_t flags = oldFlags & c_FlagN;

		if ((oldFlags & c_FlagH) || (a & 0x0F) > 0x09)
			correction |= 0x06;
		if ((oldFlags & c_FlagC) || a > 0x99)
		{
			correction |= 0x60;
			flags |= c_FlagC;
		}

		uint8_t result;
		if (oldFlags & c_FlagN)
		{
			result = static_cast<uint8_t>(a - correction);
			if ((oldFlags & c_FlagH) && (a & 0x0F) < 0x06)
				flags |= c_FlagH;
		}
		else
		{
			result = static_cast<uint8_t>(a + correction);
			if ((a & 0x0F) > 0x09)
				flags |= c_FlagH;
		}

		SetA(result);
		SetFlags(flags | c_SZXYP[result]);
	}

	// The eight CB-prefixed shifts and rotates: RLC, RRC, RL, RR, SLA, SRA, SLL, SRL.
	uint8_t Z80::Shift(uint8_t operation, uint8_t value)
	{
		const uint8_t carryIn = F() & c_FlagC;
		uint8_t carryOut;
		uint8_t result;
		switch (operation)
		{
			case 0: carryOut = value >> 7; result = static_cast<uint8_t>((value << 1) | carryOut); break;
			case 1: carryOut = value & 1; result = static_cast<uint8_t>((value >> 1) | (carryOut << 7)); break;
			case 2: carryOut = value >> 7; result = static_cast<uint8_t>((value << 1) | carryIn); break;
			case 3: carryOut = value & 1; result = static_cast<uint8_t>((value >> 1) | (carryIn << 7)); break;
			case 4: carryOut = value >> 7; result = static_cast<uint8_t>(value << 1); break;
			case 5: carryOut = value & 1; result = static_cast<uint8_t>((value >> 1) | (value & 0x80)); break;
			// SLL (undocumented): shifts left and sets bit 0.
			case 6: carryOut = value >> 7; result = static_cast<uint8_t>((value << 1) | 1); break;
			default: carryOut = value & 1; result = static_cast<uint8_t>(value >> 1); break;
		}
		SetFlags(c_SZXYP[result] | carryOut);
		return result;
	}

	// BIT: X/Y come from the tested register, or from the high byte of MEMPTR for a memory operand.
	void Z80::TestBit(uint8_t bit, uint8_t value, uint8_t undocumentedSource)
	{
		uint8_t flags = static_cast<uint8_t>((F() & c_FlagC) | c_FlagH | (undocumentedSource & c_FlagXY));
		const uint8_t masked = static_cast<uint8_t>(value & (1u << bit));
		if (masked == 0)
			flags |= c_FlagZ | c_FlagPV;
		flags |= masked & c_FlagS;
		SetFlags(flags);
	}

	void Z80::SetInputFlags(uint8_t value)
	{
		SetFlags(static_cast<uint8_t>((F() & c_FlagC) | c_SZXYP[value]));
	}

	// --- Control flow ------------------------------------------------------------------------

	void Z80::JumpRelative(bool taken)
	{
		const int8_t displacement = static_cast<int8_t>(FetchByte());
		if (taken)
		{
			Tick(5);
			m_State.PC = static_cast<uint16_t>(m_State.PC + displacement);
			m_State.WZ = m_State.PC;
		}
	}

	void Z80::Call(bool taken)
	{
		m_State.WZ = FetchWord();
		if (taken)
		{
			Tick(1);
			Push(m_State.PC);
			m_State.PC = m_State.WZ;
		}
	}

	void Z80::Return()
	{
		m_State.PC = Pop();
		m_State.WZ = m_State.PC;
	}

	void Z80::Restart(uint16_t address)
	{
		Tick(1);
		Push(m_State.PC);
		m_State.PC = address;
		m_State.WZ = address;
	}

	// --- Main opcode table -------------------------------------------------------------------

	// `hl` is the register a DD/FD prefix substitutes for HL (HL itself when unprefixed), and
	// `indexed` says whether such a prefix is in effect. The opcode fetch has already been counted.
	void Z80::Execute(uint8_t opcode, uint16_t& hl, bool indexed)
	{
		const uint8_t y = (opcode >> 3) & 7;
		const uint8_t z = opcode & 7;
		const uint8_t p = y >> 1;

		switch (opcode >> 6)
		{
			case 1:
			{
				if (opcode == 0x76)
				{
					m_State.Halted = true;
				}
				else if (z == 6)
				{
					// With an index prefix the memory forms use the real H and L.
					const uint16_t address = OperandAddress(hl, indexed);
					SetRegister8(y, m_State.HL, ReadByte(address));
				}
				else if (y == 6)
				{
					const uint16_t address = OperandAddress(hl, indexed);
					WriteByte(address, GetRegister8(z, m_State.HL));
				}
				else
				{
					SetRegister8(y, hl, GetRegister8(z, hl));
				}
				return;
			}
			case 2:
			{
				if (z == 6)
					Alu8(y, ReadByte(OperandAddress(hl, indexed)));
				else
					Alu8(y, GetRegister8(z, hl));
				return;
			}
			default:
				break;
		}

		switch (opcode)
		{
			case 0x00:	// NOP
				break;
			case 0x08:	// EX AF,AF'
				std::swap(m_State.AF, m_State.ShadowAF);
				break;
			case 0x10:	// DJNZ e
				Tick(1);
				SetB(static_cast<uint8_t>(B() - 1));
				JumpRelative(B() != 0);
				break;
			case 0x18:	// JR e
				JumpRelative(true);
				break;
			case 0x20: case 0x28: case 0x30: case 0x38:	// JR cc,e
				JumpRelative(Condition(y - 4));
				break;

			case 0x01: case 0x11: case 0x21: case 0x31:	// LD rp,nn
				RegisterPair(p, hl) = FetchWord();
				break;
			case 0x09: case 0x19: case 0x29: case 0x39:	// ADD HL,rp
				Add16(hl, RegisterPair(p, hl));
				break;

			case 0x02:	// LD (BC),A
			case 0x12:	// LD (DE),A
			{
				const uint16_t address = opcode == 0x02 ? m_State.BC : m_State.DE;
				WriteByte(address, A());
				m_State.WZ = Word(A(), static_cast<uint8_t>(address + 1));
				break;
			}
			case 0x0A:	// LD A,(BC)
			case 0x1A:	// LD A,(DE)
			{
				const uint16_t address = opcode == 0x0A ? m_State.BC : m_State.DE;
				SetA(ReadByte(address));
				m_State.WZ = static_cast<uint16_t>(address + 1);
				break;
			}
			case 0x22:	// LD (nn),HL
			{
				const uint16_t address = FetchWord();
				WriteWord(address, hl);
				m_State.WZ = static_cast<uint16_t>(address + 1);
				break;
			}
			case 0x2A:	// LD HL,(nn)
			{
				const uint16_t address = FetchWord();
				hl = ReadWord(address);
				m_State.WZ = static_cast<uint16_t>(address + 1);
				break;
			}
			case 0x32:	// LD (nn),A
			{
				const uint16_t address = FetchWord();
				WriteByte(address, A());
				m_State.WZ = Word(A(), static_cast<uint8_t>(address + 1));
				break;
			}
			case 0x3A:	// LD A,(nn)
			{
				const uint16_t address = FetchWord();
				SetA(ReadByte(address));
				m_State.WZ = static_cast<uint16_t>(address + 1);
				break;
			}

			case 0x03: case 0x13: case 0x23: case 0x33:	// INC rp
				Tick(2);
				RegisterPair(p, hl)++;
				break;
			case 0x0B: case 0x1B: case 0x2B: case 0x3B:	// DEC rp
				Tick(2);
				RegisterPair(p, hl)--;
				break;

			case 0x04: case 0x0C: case 0x14: case 0x1C: case 0x24: case 0x2C: case 0x3C:	// INC r
				SetRegister8(y, hl, Inc8(GetRegister8(y, hl)));
				break;
			case 0x05: case 0x0D: case 0x15: case 0x1D: case 0x25: case 0x2D: case 0x3D:	// DEC r
				SetRegister8(y, hl, Dec8(GetRegister8(y, hl)));
				break;
			case 0x34:	// INC (HL)
			case 0x35:	// DEC (HL)
			{
				const uint16_t address = OperandAddress(hl, indexed);
				const uint8_t value = ReadByte(address);
				Tick(1);
				WriteByte(address, opcode == 0x34 ? Inc8(value) : Dec8(value));
				break;
			}

			case 0x06: case 0x0E: case 0x16: case 0x1E: case 0x26: case 0x2E: case 0x3E:	// LD r,n
				SetRegister8(y, hl, FetchByte());
				break;
			case 0x36:	// LD (HL),n
			{
				if (indexed)
				{
					// The index addition overlaps the fetch of n, so this form is quicker than
					// the other (IX+d) instructions.
					const int8_t displacement = static_cast<int8_t>(FetchByte());
					const uint8_t value = FetchByte();
					Tick(2);
					m_State.WZ = static_cast<uint16_t>(hl + displacement);
					WriteByte(m_State.WZ, value);
				}
				else
				{
					WriteByte(hl, FetchByte());
				}
				break;
			}

			case 0x07:	// RLCA
			{
				const uint8_t a = A();
				const uint8_t result = static_cast<uint8_t>((a << 1) | (a >> 7));
				SetA(result);
				SetFlags(static_cast<uint8_t>((F() & (c_FlagS | c_FlagZ | c_FlagPV)) | (result & c_FlagXY) | (a >> 7)));
				break;
			}
			case 0x0F:	// RRCA
			{
				const uint8_t a = A();
				const uint8_t result = static_cast<uint8_t>((a >> 1) | (a << 7));
				SetA(result);
				SetFlags(static_cast<uint8_t>((F() & (c_FlagS | c_FlagZ | c_FlagPV)) | (result & c_FlagXY) | (a & 1)));
				break;
			}
			case 0x17:	// RLA
			{
				const uint8_t a = A();
				const uint8_t result = static_cast<uint8_t>((a << 1) | (F() & c_FlagC));
				SetA(result);
				SetFlags(static_cast<uint8_t>((F() & (c_FlagS | c_FlagZ | c_FlagPV)) | (result & c_FlagXY) | (a >> 7)));
				break;
			}
			case 0x1F:	// RRA
			{
				const uint8_t a = A();
				const uint8_t result = static_cast<uint8_t>((a >> 1) | ((F() & c_FlagC) << 7));
				SetA(result);
				SetFlags(static_cast<uint8_t>((F() & (c_FlagS | c_FlagZ | c_FlagPV)) | (result & c_FlagXY) | (a & 1)));
				break;
			}
			case 0x27:	// DAA
				Daa();
				break;
			case 0x2F:	// CPL
				SetA(static_cast<uint8_t>(~A()));
				SetFlags(static_cast<uint8_t>((F() & (c_FlagS | c_FlagZ | c_FlagPV | c_FlagC)) | c_FlagH | c_FlagN | (A() & c_FlagXY)));
				break;
			case 0x37:	// SCF
			{
				// X/Y: copied from A, and additionally OR-ed with the old F when the previous
				// instruction left the flags alone (Q differs from F only then).
				const uint8_t undocumented = static_cast<uint8_t>(((m_PreviousQ ^ F()) | A()) & c_FlagXY);
				SetFlags(static_cast<uint8_t>((F() & (c_FlagS | c_FlagZ | c_FlagPV)) | undocumented | c_FlagC));
				break;
			}
			case 0x3F:	// CCF
			{
				const uint8_t undocumented = static_cast<uint8_t>(((m_PreviousQ ^ F()) | A()) & c_FlagXY);
				const uint8_t carry = F() & c_FlagC;
				SetFlags(static_cast<uint8_t>((F() & (c_FlagS | c_FlagZ | c_FlagPV)) | undocumented | (carry ? c_FlagH : c_FlagC)));
				break;
			}

			case 0xC0: case 0xC8: case 0xD0: case 0xD8: case 0xE0: case 0xE8: case 0xF0: case 0xF8:	// RET cc
				Tick(1);
				if (Condition(y))
					Return();
				break;
			case 0xC1: case 0xD1: case 0xE1:	// POP rp
				RegisterPair(p, hl) = Pop();
				break;
			case 0xF1:	// POP AF
				m_State.AF = Pop();
				break;
			case 0xC9:	// RET
				Return();
				break;
			case 0xD9:	// EXX
				std::swap(m_State.BC, m_State.ShadowBC);
				std::swap(m_State.DE, m_State.ShadowDE);
				std::swap(m_State.HL, m_State.ShadowHL);
				break;
			case 0xE9:	// JP (HL)
				m_State.PC = hl;
				break;
			case 0xF9:	// LD SP,HL
				Tick(2);
				m_State.SP = hl;
				break;

			case 0xC2: case 0xCA: case 0xD2: case 0xDA: case 0xE2: case 0xEA: case 0xF2: case 0xFA:	// JP cc,nn
				m_State.WZ = FetchWord();
				if (Condition(y))
					m_State.PC = m_State.WZ;
				break;
			case 0xC3:	// JP nn
				m_State.WZ = FetchWord();
				m_State.PC = m_State.WZ;
				break;
			case 0xCB:
				ExecuteCB();
				break;
			case 0xD3:	// OUT (n),A
			{
				const uint8_t port = FetchByte();
				WritePort(Word(A(), port), A());
				m_State.WZ = Word(A(), static_cast<uint8_t>(port + 1));
				break;
			}
			case 0xDB:	// IN A,(n)
			{
				const uint16_t port = Word(A(), FetchByte());
				SetA(ReadPort(port));
				m_State.WZ = static_cast<uint16_t>(port + 1);
				break;
			}
			case 0xE3:	// EX (SP),HL
			{
				const uint16_t value = ReadWord(m_State.SP);
				Tick(1);
				WriteByte(static_cast<uint16_t>(m_State.SP + 1), High(hl));
				WriteByte(m_State.SP, Low(hl));
				Tick(2);
				hl = value;
				m_State.WZ = value;
				break;
			}
			case 0xEB:	// EX DE,HL (always the real HL, even after DD/FD)
				std::swap(m_State.DE, m_State.HL);
				break;
			case 0xF3:	// DI
				m_State.IFF1 = false;
				m_State.IFF2 = false;
				break;
			case 0xFB:	// EI
				m_State.IFF1 = true;
				m_State.IFF2 = true;
				m_State.EIPending = true;
				break;

			case 0xC4: case 0xCC: case 0xD4: case 0xDC: case 0xE4: case 0xEC: case 0xF4: case 0xFC:	// CALL cc,nn
				Call(Condition(y));
				break;
			case 0xC5: case 0xD5: case 0xE5:	// PUSH rp
				Tick(1);
				Push(RegisterPair(p, hl));
				break;
			case 0xF5:	// PUSH AF
				Tick(1);
				Push(m_State.AF);
				break;
			case 0xCD:	// CALL nn
				Call(true);
				break;
			case 0xDD:
				ExecuteIndexPrefix(m_State.IX);
				break;
			case 0xED:
				ExecuteED();
				break;
			case 0xFD:
				ExecuteIndexPrefix(m_State.IY);
				break;

			case 0xC6: case 0xCE: case 0xD6: case 0xDE: case 0xE6: case 0xEE: case 0xF6: case 0xFE:	// ALU A,n
				Alu8(y, FetchByte());
				break;
			case 0xC7: case 0xCF: case 0xD7: case 0xDF: case 0xE7: case 0xEF: case 0xF7: case 0xFF:	// RST
				Restart(static_cast<uint16_t>(y * 8));
				break;

			default:
				break;
		}
	}

	// --- DD / FD -----------------------------------------------------------------------------

	void Z80::ExecuteIndexPrefix(uint16_t& index)
	{
		// A prefix only arms the index register for the opcode that follows. If that is another
		// prefix, this one has no effect beyond its 4 T-states, and the next Step starts over at
		// the following byte with interrupts held off, exactly as the chain behaves on hardware.
		// (The peeked byte is read from the bus again by that Step.)
		const uint8_t opcode = m_Bus.Read(m_State.PC);
		if (opcode == 0xDD || opcode == 0xFD || opcode == 0xED)
		{
			m_State.PrefixPending = true;
			// Still the same instruction as far as SCF/CCF's view of the flags is concerned.
			m_State.Q = m_PreviousQ;
			return;
		}

		m_State.PC++;
		IncrementR();
		Tick(4);
		if (opcode == 0xCB)
			ExecuteIndexedCB(index);
		else
			Execute(opcode, index, true);
	}

	// --- CB ----------------------------------------------------------------------------------

	void Z80::ExecuteCB()
	{
		const uint8_t opcode = FetchOpcode();
		const uint8_t y = (opcode >> 3) & 7;
		const uint8_t z = opcode & 7;
		const uint8_t mask = static_cast<uint8_t>(1u << y);

		if (z != 6)
		{
			const uint8_t value = GetRegister8(z, m_State.HL);
			switch (opcode >> 6)
			{
				case 0: SetRegister8(z, m_State.HL, Shift(y, value)); break;
				case 1: TestBit(y, value, value); break;
				case 2: SetRegister8(z, m_State.HL, value & static_cast<uint8_t>(~mask)); break;
				default: SetRegister8(z, m_State.HL, value | mask); break;
			}
			return;
		}

		const uint8_t value = ReadByte(m_State.HL);
		Tick(1);
		switch (opcode >> 6)
		{
			case 0: WriteByte(m_State.HL, Shift(y, value)); break;
			case 1: TestBit(y, value, High(m_State.WZ)); break;
			case 2: WriteByte(m_State.HL, value & static_cast<uint8_t>(~mask)); break;
			default: WriteByte(m_State.HL, value | mask); break;
		}
	}

	// DD CB d op / FD CB d op: the displacement comes before the opcode, and the opcode is read
	// with a plain memory cycle (R is not incremented for it). Every instruction works on
	// (IX+d); the undocumented forms with a register field also copy the result to that register.
	void Z80::ExecuteIndexedCB(uint16_t index)
	{
		const int8_t displacement = static_cast<int8_t>(FetchByte());
		const uint8_t opcode = FetchByte();
		Tick(2);
		const uint8_t y = (opcode >> 3) & 7;
		const uint8_t z = opcode & 7;
		const uint8_t mask = static_cast<uint8_t>(1u << y);

		const uint16_t address = static_cast<uint16_t>(index + displacement);
		m_State.WZ = address;
		const uint8_t value = ReadByte(address);
		Tick(1);

		uint8_t result;
		switch (opcode >> 6)
		{
			case 0: result = Shift(y, value); break;
			case 1: TestBit(y, value, High(address)); return;
			case 2: result = value & static_cast<uint8_t>(~mask); break;
			default: result = value | mask; break;
		}
		WriteByte(address, result);
		if (z != 6)
			SetRegister8(z, m_State.HL, result);
	}

	// --- ED ----------------------------------------------------------------------------------

	void Z80::ExecuteED()
	{
		const uint8_t opcode = FetchOpcode();
		const uint8_t y = (opcode >> 3) & 7;
		const uint8_t z = opcode & 7;
		const uint8_t p = y >> 1;

		if ((opcode & 0xC0) == 0x40)
		{
			switch (z)
			{
				case 0:	// IN r,(C); y == 6 only sets the flags
				{
					const uint8_t value = ReadPort(m_State.BC);
					m_State.WZ = static_cast<uint16_t>(m_State.BC + 1);
					if (y != 6)
						SetRegister8(y, m_State.HL, value);
					SetInputFlags(value);
					break;
				}
				case 1:	// OUT (C),r; y == 6 outputs 0 on NMOS parts
				{
					WritePort(m_State.BC, y == 6 ? 0 : GetRegister8(y, m_State.HL));
					m_State.WZ = static_cast<uint16_t>(m_State.BC + 1);
					break;
				}
				case 2:	// SBC HL,rp / ADC HL,rp
				{
					if (y & 1)
						Adc16(RegisterPair(p, m_State.HL));
					else
						Sbc16(RegisterPair(p, m_State.HL));
					break;
				}
				case 3:	// LD (nn),rp / LD rp,(nn)
				{
					const uint16_t address = FetchWord();
					if (y & 1)
						RegisterPair(p, m_State.HL) = ReadWord(address);
					else
						WriteWord(address, RegisterPair(p, m_State.HL));
					m_State.WZ = static_cast<uint16_t>(address + 1);
					break;
				}
				case 4:	// NEG
				{
					const uint8_t value = A();
					SetA(0);
					Sub8(value, 0);
					break;
				}
				case 5:	// RETN / RETI: both restore IFF1 from IFF2
				{
					m_State.IFF1 = m_State.IFF2;
					Return();
					break;
				}
				case 6:	// IM 0/1/2
				{
					static constexpr uint8_t c_Modes[4] = { 0, 0, 1, 2 };
					m_State.InterruptMode = c_Modes[y & 3];
					break;
				}
				default:
				{
					switch (y)
					{
						case 0:	// LD I,A
							Tick(1);
							m_State.I = A();
							break;
						case 1:	// LD R,A
							Tick(1);
							m_State.R = A();
							break;
						case 2:	// LD A,I
						case 3:	// LD A,R
							Tick(1);
							SetA(y == 2 ? m_State.I : m_State.R);
							SetFlags(static_cast<uint8_t>((F() & c_FlagC) | c_SZXY[A()] | (m_State.IFF2 ? c_FlagPV : 0)));
							m_State.LoadedIR = true;
							break;
						case 4:	// RRD
						case 5:	// RLD
						{
							const uint8_t value = ReadByte(m_State.HL);
							const uint8_t a = A();
							Tick(4);
							if (y == 4)
							{
								WriteByte(m_State.HL, static_cast<uint8_t>((a << 4) | (value >> 4)));
								SetA(static_cast<uint8_t>((a & 0xF0) | (value & 0x0F)));
							}
							else
							{
								WriteByte(m_State.HL, static_cast<uint8_t>((value << 4) | (a & 0x0F)));
								SetA(static_cast<uint8_t>((a & 0xF0) | (value >> 4)));
							}
							m_State.WZ = static_cast<uint16_t>(m_State.HL + 1);
							SetFlags(static_cast<uint8_t>((F() & c_FlagC) | c_SZXYP[A()]));
							break;
						}
						default:	// ED 77 / ED 7F: no operation
							break;
					}
					break;
				}
			}
			return;
		}

		switch (opcode)
		{
			case 0xA0: BlockLoad(1, false); break;		// LDI
			case 0xA1: BlockCompare(1, false); break;	// CPI
			case 0xA2: BlockInput(1, false); break;		// INI
			case 0xA3: BlockOutput(1, false); break;	// OUTI
			case 0xA8: BlockLoad(-1, false); break;		// LDD
			case 0xA9: BlockCompare(-1, false); break;	// CPD
			case 0xAA: BlockInput(-1, false); break;	// IND
			case 0xAB: BlockOutput(-1, false); break;	// OUTD
			case 0xB0: BlockLoad(1, true); break;		// LDIR
			case 0xB1: BlockCompare(1, true); break;	// CPIR
			case 0xB2: BlockInput(1, true); break;		// INIR
			case 0xB3: BlockOutput(1, true); break;		// OTIR
			case 0xB8: BlockLoad(-1, true); break;		// LDDR
			case 0xB9: BlockCompare(-1, true); break;	// CPDR
			case 0xBA: BlockInput(-1, true); break;		// INDR
			case 0xBB: BlockOutput(-1, true); break;	// OTDR
			default:
				// Every other ED opcode is an 8 T-state no-operation.
				break;
		}
	}

	void Z80::BlockLoad(int32_t direction, bool repeat)
	{
		const uint8_t value = ReadByte(m_State.HL);
		WriteByte(m_State.DE, value);
		Tick(2);
		m_State.HL = static_cast<uint16_t>(m_State.HL + direction);
		m_State.DE = static_cast<uint16_t>(m_State.DE + direction);
		m_State.BC--;

		// X and Y come from bits 3 and 1 of (A + the byte copied).
		const uint8_t sum = static_cast<uint8_t>(A() + value);
		uint8_t flags = static_cast<uint8_t>(F() & (c_FlagS | c_FlagZ | c_FlagC));
		if (m_State.BC != 0)
			flags |= c_FlagPV;

		if (repeat && m_State.BC != 0)
		{
			// The instruction is re-executed: PC steps back over it, and X/Y end up holding
			// bits of the high byte of PC (through MEMPTR) instead.
			Tick(5);
			m_State.PC -= 2;
			m_State.WZ = static_cast<uint16_t>(m_State.PC + 1);
			flags |= High(m_State.PC) & c_FlagXY;
		}
		else
		{
			flags |= static_cast<uint8_t>((sum & c_FlagX) | ((sum << 4) & c_FlagY));
		}
		SetFlags(flags);
	}

	void Z80::BlockCompare(int32_t direction, bool repeat)
	{
		const uint8_t value = ReadByte(m_State.HL);
		Tick(5);
		const uint8_t a = A();
		const uint8_t result = static_cast<uint8_t>(a - value);
		const uint8_t halfCarry = static_cast<uint8_t>((a ^ value ^ result) & c_FlagH);
		m_State.HL = static_cast<uint16_t>(m_State.HL + direction);
		m_State.WZ = static_cast<uint16_t>(m_State.WZ + direction);
		m_State.BC--;

		uint8_t flags = static_cast<uint8_t>((F() & c_FlagC) | (c_SZXY[result] & (c_FlagS | c_FlagZ)) | halfCarry | c_FlagN);
		if (m_State.BC != 0)
			flags |= c_FlagPV;

		if (repeat && m_State.BC != 0 && result != 0)
		{
			Tick(5);
			m_State.PC -= 2;
			m_State.WZ = static_cast<uint16_t>(m_State.PC + 1);
			flags |= High(m_State.PC) & c_FlagXY;
		}
		else
		{
			// X and Y come from bits 3 and 1 of (A - value - H).
			const uint8_t adjusted = static_cast<uint8_t>(result - (halfCarry ? 1 : 0));
			flags |= static_cast<uint8_t>((adjusted & c_FlagX) | ((adjusted << 4) & c_FlagY));
		}
		SetFlags(flags);
	}

	// Flags shared by INI/IND/OUTI/OUTD and their repeating forms. `sum` is the transferred byte
	// plus an 8-bit register value that depends on the instruction (C±1 for input, L for output).
	void Z80::SetBlockIOFlags(uint8_t value, uint32_t sum, bool repeating)
	{
		const uint8_t b = B();
		uint8_t flags = c_SZXY[b];
		if (value & 0x80)
			flags |= c_FlagN;
		if (sum > 0xFF)
			flags |= c_FlagH | c_FlagC;
		if (EvenParity(static_cast<uint8_t>((sum & 7) ^ b)))
			flags |= c_FlagPV;

		if (repeating)
		{
			// While repeating, the CPU reuses its adder to step PC back, which leaks into the
			// flags: X/Y from PC's high byte, and H and P/V adjusted by a carry into / borrow
			// out of B's low nibble.
			flags = static_cast<uint8_t>((flags & ~c_FlagXY) | (High(m_State.PC) & c_FlagXY));
			if (flags & c_FlagC)
			{
				flags &= static_cast<uint8_t>(~c_FlagH);
				if (value & 0x80)
				{
					if (!EvenParity(static_cast<uint8_t>((b - 1) & 7)))
						flags ^= c_FlagPV;
					if ((b & 0x0F) == 0x00)
						flags |= c_FlagH;
				}
				else
				{
					if (!EvenParity(static_cast<uint8_t>((b + 1) & 7)))
						flags ^= c_FlagPV;
					if ((b & 0x0F) == 0x0F)
						flags |= c_FlagH;
				}
			}
			else if (!EvenParity(static_cast<uint8_t>(b & 7)))
			{
				flags ^= c_FlagPV;
			}
		}
		SetFlags(flags);
	}

	void Z80::BlockInput(int32_t direction, bool repeat)
	{
		Tick(1);
		m_State.WZ = static_cast<uint16_t>(m_State.BC + direction);
		const uint8_t value = ReadPort(m_State.BC);
		WriteByte(m_State.HL, value);
		m_State.HL = static_cast<uint16_t>(m_State.HL + direction);
		SetB(static_cast<uint8_t>(B() - 1));

		const uint32_t sum = static_cast<uint32_t>(value) + static_cast<uint8_t>(C() + direction);
		const bool repeating = repeat && B() != 0;
		if (repeating)
		{
			// Unlike LDIR/CPIR, stepping PC back leaves MEMPTR alone here.
			Tick(5);
			m_State.PC -= 2;
		}
		SetBlockIOFlags(value, sum, repeating);
	}

	void Z80::BlockOutput(int32_t direction, bool repeat)
	{
		Tick(1);
		const uint8_t value = ReadByte(m_State.HL);
		// B is decremented before it appears on the upper address lines.
		SetB(static_cast<uint8_t>(B() - 1));
		WritePort(m_State.BC, value);
		m_State.HL = static_cast<uint16_t>(m_State.HL + direction);
		m_State.WZ = static_cast<uint16_t>(m_State.BC + direction);

		const uint32_t sum = static_cast<uint32_t>(value) + Low(m_State.HL);
		const bool repeating = repeat && B() != 0;
		if (repeating)
		{
			// Unlike LDIR/CPIR, stepping PC back leaves MEMPTR alone here.
			Tick(5);
			m_State.PC -= 2;
		}
		SetBlockIOFlags(value, sum, repeating);
	}

}
