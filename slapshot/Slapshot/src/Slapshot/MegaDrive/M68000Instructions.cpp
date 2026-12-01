#include "Slapshot/MegaDrive/M68000.h"

#include <bit>

// Instruction handlers and the bus / effective-address helpers they use. Cycle counts are the
// totals from section 8 of the M68000 User's Manual; where the manual is known to disagree with
// the silicon the measured value is used and the place says so.

namespace Slapshot::MegaDrive {

	namespace {
		constexpr uint32_t Byte = 0;
		constexpr uint32_t Word = 1;
		constexpr uint32_t Long = 2;

		constexpr uint32_t c_Mask[3] = { 0xFF, 0xFFFF, 0xFFFFFFFF };
		constexpr uint32_t c_Msb[3] = { 0x80, 0x8000, 0x80000000 };
		constexpr uint32_t c_Bits[3] = { 8, 16, 32 };

		constexpr uint32_t c_FlagC = 0x01;
		constexpr uint32_t c_FlagV = 0x02;
		constexpr uint32_t c_FlagZ = 0x04;
		constexpr uint32_t c_FlagN = 0x08;
		constexpr uint32_t c_FlagX = 0x10;

		constexpr uint16_t c_SrSupervisor = 0x2000;
		constexpr uint16_t c_SrTrace = 0x8000;
		constexpr uint32_t c_VectorAutoVectorBase = 24;

		// Tables below are indexed by addressing mode: Dn, An, (An), (An)+, -(An), d16(An),
		// d8(An,Xn), abs.w, abs.l, d16(PC), d8(PC,Xn), #imm.
		constexpr uint32_t EaIndex(uint32_t mode, uint32_t reg)
		{
			return mode < 7 ? mode : 7 + reg;
		}

		// Effective address calculation time, including the operand fetch: [byte/word, long].
		constexpr uint8_t c_EaCycles[2][12] =
		{
			{ 0, 0, 4, 4, 6, 8, 10, 8, 12, 8, 10, 4 },
			{ 0, 0, 8, 8, 10, 12, 14, 12, 16, 12, 14, 8 },
		};
		// Extra time MOVE spends on its destination: [byte/word, long].
		constexpr uint8_t c_MoveDestCycles[2][9] =
		{
			{ 0, 0, 4, 4, 4, 8, 10, 8, 12 },
			{ 0, 0, 8, 8, 8, 12, 14, 12, 16 },
		};
		constexpr uint8_t c_JmpCycles[12] = { 0, 0, 8, 0, 0, 10, 14, 10, 12, 10, 14, 0 };
		constexpr uint8_t c_LeaCycles[12] = { 0, 0, 4, 0, 0, 8, 12, 8, 12, 8, 12, 0 };
		constexpr uint8_t c_MovemToRegistersCycles[12] = { 0, 0, 12, 12, 0, 16, 18, 16, 20, 16, 18, 0 };
		constexpr uint8_t c_MovemToMemoryCycles[12] = { 0, 0, 8, 0, 8, 12, 14, 12, 16, 0, 0, 0 };

		constexpr uint32_t SignExtend(uint32_t value, uint32_t size)
		{
			if (size == Byte)
				return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(value)));
			if (size == Word)
				return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(value)));
			return value;
		}

		// DIVU execution time (Motorola only documents the maximum, 140). The microcode runs a
		// 15-step restoring division; each step is cheaper when a one is shifted out of the
		// dividend or when the trial subtraction succeeds.
		int32_t DivuCycles(uint32_t dividend, uint32_t divisor)
		{
			int32_t halfCycles = 38;
			const uint32_t shiftedDivisor = divisor << 16;
			for (int i = 0; i < 15; i++)
			{
				const bool carry = (dividend & 0x80000000) != 0;
				dividend <<= 1;
				if (carry)
				{
					dividend -= shiftedDivisor;
				}
				else
				{
					halfCycles += 2;
					if (dividend >= shiftedDivisor)
					{
						dividend -= shiftedDivisor;
						halfCycles--;
					}
				}
			}
			return halfCycles * 2;
		}

		// DIVS execution time (documented maximum 158). The microcode divides absolute values
		// and fixes the signs afterwards; the time depends on the signs and on the zero bits
		// in the upper 15 bits of the absolute quotient.
		int32_t DivsCycles(int32_t dividend, int32_t divisor)
		{
			int32_t halfCycles = 6;
			if (dividend < 0)
				halfCycles++;

			const uint32_t absDividend = dividend < 0 ? 0u - static_cast<uint32_t>(dividend) : static_cast<uint32_t>(dividend);
			const uint32_t absDivisor = divisor < 0 ? 0u - static_cast<uint32_t>(divisor) : static_cast<uint32_t>(divisor);
			if ((absDividend >> 16) >= absDivisor)
				return (halfCycles + 2) * 2;

			uint32_t absQuotient = absDividend / absDivisor;
			halfCycles += 55;
			if (divisor >= 0)
			{
				if (dividend >= 0)
					halfCycles--;
				else
					halfCycles++;
			}
			for (int i = 0; i < 15; i++)
			{
				if ((absQuotient & 0x8000) == 0)
					halfCycles++;
				absQuotient <<= 1;
			}
			return halfCycles * 2;
		}
	}

	// ---------------------------------------------------------------------------------------
	// Registers and bus
	// ---------------------------------------------------------------------------------------

	inline void M68000::SetD(uint32_t index, uint32_t size, uint32_t value)
	{
		const uint32_t mask = c_Mask[size];
		m_R[index] = (m_R[index] & ~mask) | (value & mask);
	}

	inline uint32_t M68000::Read8(uint32_t address)
	{
		if (m_Fault) [[unlikely]]
			return 0;
		return m_Bus.Read8(address & AddressMask);
	}

	inline uint32_t M68000::Read16(uint32_t address)
	{
		if ((address & 1) | static_cast<uint32_t>(m_Fault)) [[unlikely]]
		{
			RecordFault(3, address, true, false);
			return 0;
		}
		return m_Bus.Read16(address & AddressMask);
	}

	inline uint32_t M68000::Read32(uint32_t address)
	{
		if ((address & 1) | static_cast<uint32_t>(m_Fault)) [[unlikely]]
		{
			RecordFault(3, address, true, false);
			return 0;
		}
		const uint32_t high = m_Bus.Read16(address & AddressMask);
		const uint32_t low = m_Bus.Read16((address + 2) & AddressMask);
		return (high << 16) | low;
	}

	inline void M68000::Write8(uint32_t address, uint32_t value)
	{
		if (m_Fault) [[unlikely]]
			return;
		m_Bus.Write8(address & AddressMask, static_cast<uint8_t>(value));
	}

	inline void M68000::Write16(uint32_t address, uint32_t value)
	{
		if ((address & 1) | static_cast<uint32_t>(m_Fault)) [[unlikely]]
		{
			RecordFault(3, address, false, false);
			return;
		}
		m_Bus.Write16(address & AddressMask, static_cast<uint16_t>(value));
	}

	inline void M68000::Write32(uint32_t address, uint32_t value)
	{
		if ((address & 1) | static_cast<uint32_t>(m_Fault)) [[unlikely]]
		{
			RecordFault(3, address, false, false);
			return;
		}
		m_Bus.Write16(address & AddressMask, static_cast<uint16_t>(value >> 16));
		m_Bus.Write16((address + 2) & AddressMask, static_cast<uint16_t>(value));
	}

	inline uint32_t M68000::ReadMemory(uint32_t address, uint32_t size)
	{
		if (size == Byte)
			return Read8(address);
		if (size == Word)
			return Read16(address);
		return Read32(address);
	}

	inline void M68000::WriteMemory(uint32_t address, uint32_t size, uint32_t value)
	{
		if (size == Byte)
			Write8(address, value);
		else if (size == Word)
			Write16(address, value);
		else
			Write32(address, value);
	}

	// Extension words always follow an even PC (an odd PC faults before the opcode is fetched).
	inline uint32_t M68000::Fetch16()
	{
		const uint32_t value = m_Bus.Read16(m_PC & AddressMask);
		m_PC += 2;
		return value;
	}

	inline uint32_t M68000::Fetch32()
	{
		const uint32_t high = Fetch16();
		return (high << 16) | Fetch16();
	}

	void M68000::Push16(uint32_t value)
	{
		A(7) -= 2;
		Write16(A(7), value);
	}

	void M68000::Push32(uint32_t value)
	{
		A(7) -= 4;
		Write32(A(7), value);
	}

	uint32_t M68000::Pop16()
	{
		const uint32_t value = Read16(A(7));
		A(7) += 2;
		return value;
	}

	uint32_t M68000::Pop32()
	{
		const uint32_t value = Read32(A(7));
		A(7) += 4;
		return value;
	}

	// ---------------------------------------------------------------------------------------
	// Effective addresses
	// ---------------------------------------------------------------------------------------

	// Brief extension word: D/A, register, W/L, then an 8-bit displacement. The 68000 ignores
	// the scale and full-format bits that later processors gave a meaning to.
	inline uint32_t M68000::IndexedAddress(uint32_t base)
	{
		const uint32_t extension = Fetch16();
		uint32_t index = m_R[extension >> 12];
		if ((extension & 0x800) == 0)
			index = SignExtend(index, Word);
		return base + index + SignExtend(extension, Byte);
	}

	// Address of a memory operand (modes 2..7 except immediate). Applies the post-increment or
	// pre-decrement; a byte access through A7 moves it by two so the stack stays word aligned.
	inline uint32_t M68000::ComputeEa(uint32_t mode, uint32_t reg, uint32_t size)
	{
		switch (mode)
		{
			case 2:
				return A(reg);
			case 3:
			{
				const uint32_t address = A(reg);
				A(reg) += (size == Byte && reg == 7) ? 2u : (1u << size);
				return address;
			}
			case 4:
				A(reg) -= (size == Byte && reg == 7) ? 2u : (1u << size);
				return A(reg);
			case 5:
				return A(reg) + SignExtend(Fetch16(), Word);
			case 6:
				return IndexedAddress(A(reg));
			default:
				break;
		}
		switch (reg)
		{
			case 0:
				return SignExtend(Fetch16(), Word);
			case 1:
				return Fetch32();
			case 2:
			{
				// PC-relative displacements are relative to the address of the extension word.
				const uint32_t base = m_PC;
				return base + SignExtend(Fetch16(), Word);
			}
			default:
			{
				const uint32_t base = m_PC;
				return IndexedAddress(base);
			}
		}
	}

	// Reads a source operand in any addressing mode and charges its calculation time.
	inline uint32_t M68000::ReadEa(uint32_t mode, uint32_t reg, uint32_t size)
	{
		m_Cycles += c_EaCycles[size == Long][EaIndex(mode, reg)];
		if (mode < 2)
			return m_R[mode * 8 + reg] & c_Mask[size];
		if (mode == 7 && reg == 4)
			return size == Long ? Fetch32() : (Fetch16() & c_Mask[size]);
		return ReadMemory(ComputeEa(mode, reg, size), size);
	}

	// Reads an operand that StoreOperand will write back (data register or memory).
	inline uint32_t M68000::LoadOperand(uint32_t mode, uint32_t reg, uint32_t size)
	{
		if (mode == 0)
			return D(reg) & c_Mask[size];
		m_Cycles += c_EaCycles[size == Long][EaIndex(mode, reg)];
		m_OperandAddress = ComputeEa(mode, reg, size);
		return ReadMemory(m_OperandAddress, size);
	}

	inline void M68000::StoreOperand(uint32_t mode, uint32_t reg, uint32_t size, uint32_t value)
	{
		if (mode == 0)
			SetD(reg, size, value);
		else
			WriteMemory(m_OperandAddress, size, value);
	}

	// ---------------------------------------------------------------------------------------
	// Flags and arithmetic
	// ---------------------------------------------------------------------------------------

	inline bool M68000::TestCondition(uint32_t condition) const
	{
		const bool c = (m_SR & c_FlagC) != 0;
		const bool v = (m_SR & c_FlagV) != 0;
		const bool z = (m_SR & c_FlagZ) != 0;
		const bool n = (m_SR & c_FlagN) != 0;
		bool result = false;
		switch (condition >> 1)
		{
			case 0: result = true; break;
			case 1: result = !c && !z; break;
			case 2: result = !c; break;
			case 3: result = !z; break;
			case 4: result = !v; break;
			case 5: result = !n; break;
			case 6: result = n == v; break;
			default: result = n == v && !z; break;
		}
		return (condition & 1) ? !result : result;
	}

	inline void M68000::SetLogicFlags(uint32_t result, uint32_t size)
	{
		uint32_t ccr = m_SR & c_FlagX;
		if (result & c_Msb[size])
			ccr |= c_FlagN;
		if ((result & c_Mask[size]) == 0)
			ccr |= c_FlagZ;
		SetCcr(ccr);
	}

	inline uint32_t M68000::AddWithFlags(uint32_t source, uint32_t dest, uint32_t extend, uint32_t size, bool stickyZero)
	{
		const uint32_t msb = c_Msb[size];
		const uint64_t wide = static_cast<uint64_t>(source) + dest + extend;
		const uint32_t result = static_cast<uint32_t>(wide) & c_Mask[size];
		uint32_t ccr = 0;
		if ((wide >> c_Bits[size]) & 1)
			ccr |= c_FlagX | c_FlagC;
		if ((source ^ result) & (dest ^ result) & msb)
			ccr |= c_FlagV;
		if (result & msb)
			ccr |= c_FlagN;
		// ADDX only ever clears Z, so a multi-precision result is zero when every part was.
		if (result == 0)
			ccr |= stickyZero ? (m_SR & c_FlagZ) : c_FlagZ;
		SetCcr(ccr);
		return result;
	}

	// dest - source - extend.
	inline uint32_t M68000::SubWithFlags(uint32_t source, uint32_t dest, uint32_t extend, uint32_t size, bool setExtend, bool stickyZero)
	{
		const uint32_t msb = c_Msb[size];
		const uint64_t wide = static_cast<uint64_t>(dest) - source - extend;
		const uint32_t result = static_cast<uint32_t>(wide) & c_Mask[size];
		uint32_t ccr = setExtend ? 0 : (m_SR & c_FlagX);
		if ((wide >> c_Bits[size]) & 1)
			ccr |= setExtend ? (c_FlagX | c_FlagC) : c_FlagC;
		if ((source ^ dest) & (result ^ dest) & msb)
			ccr |= c_FlagV;
		if (result & msb)
			ccr |= c_FlagN;
		if (result == 0)
			ccr |= stickyZero ? (m_SR & c_FlagZ) : c_FlagZ;
		SetCcr(ccr);
		return result;
	}

	// ABCD as the 68000 computes it: a binary add followed by a correction of 6 per digit that
	// produced a decimal carry. N and V are officially undefined; they follow the corrected
	// result, and operands that are not valid BCD give the same answers as the real chip.
	uint32_t M68000::AddBcd(uint32_t source, uint32_t dest)
	{
		const uint32_t extend = (m_SR >> 4) & 1;
		const uint32_t sum = source + dest + extend;
		// Binary carries out of bit 3 and bit 7.
		const uint32_t binaryCarry = ((source & dest) | (~sum & source) | (~sum & dest)) & 0x88;
		// Digits that exceed 9 without carrying.
		const uint32_t decimalCarry = (((sum + 0x66) ^ sum) & 0x110) >> 1;
		const uint32_t carries = binaryCarry | decimalCarry;
		const uint32_t correction = carries - (carries >> 2);
		const uint32_t result = sum + correction;

		uint32_t ccr = 0;
		if ((binaryCarry | (sum & ~result)) & 0x80)
			ccr |= c_FlagX | c_FlagC;
		if (~sum & result & 0x80)
			ccr |= c_FlagV;
		if (result & 0x80)
			ccr |= c_FlagN;
		if ((result & 0xFF) == 0)
			ccr |= m_SR & c_FlagZ;
		SetCcr(ccr);
		return result & 0xFF;
	}

	// SBCD / NBCD: dest - source - X with the same binary-then-correct scheme as AddBcd.
	uint32_t M68000::SubBcd(uint32_t source, uint32_t dest)
	{
		const uint32_t extend = (m_SR >> 4) & 1;
		const uint32_t difference = dest - source - extend;
		const uint32_t borrows = ((~dest & source) | (difference & ~dest) | (difference & source)) & 0x88;
		const uint32_t correction = borrows - (borrows >> 2);
		const uint32_t result = difference - correction;

		uint32_t ccr = 0;
		if ((borrows | (~difference & result)) & 0x80)
			ccr |= c_FlagX | c_FlagC;
		if (difference & ~result & 0x80)
			ccr |= c_FlagV;
		if (result & 0x80)
			ccr |= c_FlagN;
		if ((result & 0xFF) == 0)
			ccr |= m_SR & c_FlagZ;
		SetCcr(ccr);
		return result & 0xFF;
	}

	// kind: 0 arithmetic, 1 logical, 2 rotate through X, 3 rotate.
	uint32_t M68000::Shift(uint32_t kind, bool left, uint32_t size, uint32_t value, uint32_t count)
	{
		const uint32_t bits = c_Bits[size];
		const uint32_t mask = c_Mask[size];
		const uint32_t msb = c_Msb[size];
		uint32_t result = value;
		uint32_t ccr = m_SR & c_FlagX;

		switch (kind)
		{
			case 0: case 1:
			{
				if (count == 0)
					break;
				uint32_t carry = 0;
				if (left)
				{
					if (count < bits)
					{
						carry = (value >> (bits - count)) & 1;
						result = (value << count) & mask;
					}
					else
					{
						carry = count == bits ? (value & 1) : 0;
						result = 0;
					}
					if (kind == 0)
					{
						// ASL sets V when the sign bit changed at any point during the shift.
						bool overflow;
						if (count >= bits)
						{
							overflow = value != 0;
						}
						else
						{
							const uint32_t top = mask & ~static_cast<uint32_t>(static_cast<uint64_t>(mask) >> (count + 1));
							overflow = (value & top) != 0 && (value & top) != top;
						}
						if (overflow)
							ccr |= c_FlagV;
					}
				}
				else if (kind == 0)
				{
					const bool negative = (value & msb) != 0;
					if (count < bits)
					{
						carry = (value >> (count - 1)) & 1;
						result = value >> count;
						if (negative)
							result |= mask & ~(mask >> count);
					}
					else
					{
						carry = negative ? 1 : 0;
						result = negative ? mask : 0;
					}
				}
				else
				{
					if (count < bits)
					{
						carry = (value >> (count - 1)) & 1;
						result = value >> count;
					}
					else
					{
						carry = count == bits ? (value >> (bits - 1)) & 1 : 0;
						result = 0;
					}
				}
				ccr = (ccr & c_FlagV) | (carry ? (c_FlagX | c_FlagC) : 0);
				break;
			}
			case 2:
			{
				// A (bits + 1)-bit rotate with X as the extra top bit. C always ends up equal to X.
				const uint32_t total = bits + 1;
				const uint32_t n = count % total;
				uint64_t wide = (static_cast<uint64_t>((m_SR >> 4) & 1) << bits) | value;
				if (n != 0)
				{
					if (left)
						wide = (wide << n) | (wide >> (total - n));
					else
						wide = (wide >> n) | (wide << (total - n));
				}
				result = static_cast<uint32_t>(wide) & mask;
				ccr = ((wide >> bits) & 1) ? (c_FlagX | c_FlagC) : 0;
				break;
			}
			default:
			{
				const uint32_t n = count & (bits - 1);
				if (n != 0)
				{
					if (left)
						result = ((value << n) | (value >> (bits - n))) & mask;
					else
						result = ((value >> n) | (value << (bits - n))) & mask;
				}
				if (count != 0 && (left ? (result & 1) != 0 : (result & msb) != 0))
					ccr |= c_FlagC;
				break;
			}
		}

		if (result & msb)
			ccr |= c_FlagN;
		if (result == 0)
			ccr |= c_FlagZ;
		SetCcr(ccr);
		return result;
	}

	// ---------------------------------------------------------------------------------------
	// Exception processing
	// ---------------------------------------------------------------------------------------

	void M68000::RaiseException(uint32_t vector, uint32_t returnPC, int32_t cycles)
	{
		const uint16_t oldSR = m_SR;
		m_ExceptionTaken = true;
		SetSR(static_cast<uint16_t>((oldSR | c_SrSupervisor) & ~c_SrTrace));
		Push32(returnPC);
		Push16(oldSR);
		m_PC = Read32(vector * 4);
		m_Cycles += cycles;
	}

	bool M68000::RequirePrivilege()
	{
		if (m_SR & c_SrSupervisor)
			return true;
		RaiseException(8, m_InstructionPC, 34);
		return false;
	}

	void M68000::ProcessInterrupt(uint32_t level)
	{
		const uint16_t oldSR = m_SR;
		m_ExceptionTaken = true;
		m_Stopped = false;
		if (level == 7)
			m_NmiPending = false;
		SetSR(static_cast<uint16_t>(((oldSR | c_SrSupervisor) & ~(c_SrTrace | 0x0700)) | (level << 8)));

		uint32_t vector = m_Bus.AcknowledgeInterrupt(static_cast<uint8_t>(level));
		if (vector == M68000Bus::AutoVector)
			vector = c_VectorAutoVectorBase + level;

		Push32(m_PC);
		Push16(oldSR);
		m_PC = Read32(vector * 4);
		m_Cycles += 44;
	}

	// Group 0 exception (bus or address error). The instruction is abandoned: the data and address
	// registers are put back to their values at the start of the instruction, which is simpler
	// than the real chip (there the registers reflect however far the microcode got). The stacked
	// PC is the address of the word after the last one fetched, also an approximation.
	void M68000::ProcessFault()
	{
		SetSR(m_SavedSR);
		m_R = m_SavedR;

		const uint16_t oldSR = m_SR;
		m_Fault = false;
		m_ExceptionTaken = true;
		SetSR(static_cast<uint16_t>((oldSR | c_SrSupervisor) & ~c_SrTrace));
		Push32(m_FaultPC);
		Push16(oldSR);
		Push16(m_Opcode);
		Push32(m_FaultAddress);
		Push16((m_Opcode & 0xFFE0) | m_FaultStatus);
		m_PC = Read32(m_FaultVector * 4);
		m_Cycles += 50;

		if (m_Fault)
		{
			// A second bus or address error while stacking the first (double bus fault): the
			// processor halts until it is reset.
			m_Halted = true;
			m_Fault = false;
		}
	}

	// ---------------------------------------------------------------------------------------
	// Exceptions raised by decoding
	// ---------------------------------------------------------------------------------------

	void M68000::OpIllegal(uint32_t)
	{
		RaiseException(4, m_InstructionPC, 34);
	}

	void M68000::OpLineA(uint32_t)
	{
		RaiseException(10, m_InstructionPC, 34);
	}

	void M68000::OpLineF(uint32_t)
	{
		RaiseException(11, m_InstructionPC, 34);
	}

	// ---------------------------------------------------------------------------------------
	// Line 0: immediates, bit operations, MOVEP
	// ---------------------------------------------------------------------------------------

	// ORI, ANDI, SUBI, ADDI, EORI, CMPI.
	void M68000::OpImmediate(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t size = (opcode >> 6) & 3;
		const uint32_t operation = (opcode >> 9) & 7;
		const uint32_t immediate = size == Long ? Fetch32() : (Fetch16() & c_Mask[size]);
		const uint32_t dest = LoadOperand(mode, reg, size);
		const bool isLong = size == Long;

		if (operation == 6)
		{
			SubWithFlags(immediate, dest, 0, size, false, false);
			if (mode == 0)
				m_Cycles += isLong ? 14 : 8;
			else
				m_Cycles += isLong ? 12 : 8;
			return;
		}

		uint32_t result;
		switch (operation)
		{
			case 0: result = dest | immediate; SetLogicFlags(result, size); break;
			case 1: result = dest & immediate; SetLogicFlags(result, size); break;
			case 2: result = SubWithFlags(immediate, dest, 0, size, true, false); break;
			case 3: result = AddWithFlags(immediate, dest, 0, size, false); break;
			default: result = dest ^ immediate; SetLogicFlags(result, size); break;
		}
		StoreOperand(mode, reg, size, result);
		// The manual lists ANDI.L #,Dn as 14; it shares the 16-clock microcode of ORI and EORI.
		if (mode == 0)
			m_Cycles += isLong ? 16 : 8;
		else
			m_Cycles += isLong ? 20 : 12;
	}

	void M68000::OpImmediateToCcr(uint32_t opcode)
	{
		const uint32_t immediate = Fetch16() & 0x1F;
		const uint32_t ccr = m_SR & 0x1F;
		switch ((opcode >> 9) & 7)
		{
			case 0: SetCcr(ccr | immediate); break;
			case 1: SetCcr(ccr & immediate); break;
			default: SetCcr(ccr ^ immediate); break;
		}
		m_Cycles += 20;
	}

	void M68000::OpImmediateToSr(uint32_t opcode)
	{
		if (!RequirePrivilege())
			return;
		const uint32_t immediate = Fetch16();
		switch ((opcode >> 9) & 7)
		{
			case 0: SetSR(static_cast<uint16_t>(m_SR | immediate)); break;
			case 1: SetSR(static_cast<uint16_t>(m_SR & immediate)); break;
			default: SetSR(static_cast<uint16_t>(m_SR ^ immediate)); break;
		}
		m_Cycles += 20;
	}

	// BTST, BCHG, BCLR, BSET. A data register is a 32-bit operand, memory an 8-bit one.
	void M68000::BitOperation(uint32_t opcode, uint32_t bit, int32_t extraCycles)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t operation = (opcode >> 6) & 3;

		if (mode == 0)
		{
			bit &= 31;
			const uint32_t mask = 1u << bit;
			const uint32_t value = D(reg);
			SetCcr((m_SR & ~c_FlagZ) | ((value & mask) ? 0 : c_FlagZ));
			// The register forms take two clocks longer when the bit is in the upper word.
			const int32_t highBit = bit >= 16 ? 2 : 0;
			switch (operation)
			{
				case 0: m_Cycles += 6; break;
				case 1: D(reg) = value ^ mask; m_Cycles += 6 + highBit; break;
				case 2: D(reg) = value & ~mask; m_Cycles += 8 + highBit; break;
				default: D(reg) = value | mask; m_Cycles += 6 + highBit; break;
			}
			m_Cycles += extraCycles;
			return;
		}

		const uint32_t mask = 1u << (bit & 7);
		if (operation == 0)
		{
			const uint32_t value = ReadEa(mode, reg, Byte);
			SetCcr((m_SR & ~c_FlagZ) | ((value & mask) ? 0 : c_FlagZ));
			m_Cycles += 4 + extraCycles;
			return;
		}

		const uint32_t value = LoadOperand(mode, reg, Byte);
		SetCcr((m_SR & ~c_FlagZ) | ((value & mask) ? 0 : c_FlagZ));
		switch (operation)
		{
			case 1: StoreOperand(mode, reg, Byte, value ^ mask); break;
			case 2: StoreOperand(mode, reg, Byte, value & ~mask); break;
			default: StoreOperand(mode, reg, Byte, value | mask); break;
		}
		m_Cycles += 8 + extraCycles;
	}

	void M68000::OpBitDynamic(uint32_t opcode)
	{
		BitOperation(opcode, D((opcode >> 9) & 7), 0);
	}

	void M68000::OpBitStatic(uint32_t opcode)
	{
		const uint32_t bit = Fetch16() & 0xFF;
		BitOperation(opcode, bit, 4);
	}

	// MOVEP transfers a word or long to or from alternate bytes of memory, high byte first.
	void M68000::OpMovep(uint32_t opcode)
	{
		const uint32_t dataReg = (opcode >> 9) & 7;
		const bool isLong = (opcode & 0x40) != 0;
		const bool toMemory = (opcode & 0x80) != 0;
		uint32_t address = A(opcode & 7) + SignExtend(Fetch16(), Word);
		const uint32_t count = isLong ? 4 : 2;

		if (toMemory)
		{
			const uint32_t value = D(dataReg);
			for (uint32_t i = 0; i < count; i++)
			{
				Write8(address, value >> ((count - 1 - i) * 8));
				address += 2;
			}
		}
		else
		{
			uint32_t value = 0;
			for (uint32_t i = 0; i < count; i++)
			{
				value = (value << 8) | Read8(address);
				address += 2;
			}
			SetD(dataReg, isLong ? Long : Word, value);
		}
		m_Cycles += isLong ? 24 : 16;
	}

	// ---------------------------------------------------------------------------------------
	// Lines 1-3: MOVE
	// ---------------------------------------------------------------------------------------

	void M68000::OpMove(uint32_t opcode)
	{
		static constexpr uint8_t c_SizeOfLine[4] = { 0, Byte, Long, Word };
		const uint32_t size = c_SizeOfLine[opcode >> 12];
		const uint32_t destMode = (opcode >> 6) & 7;
		const uint32_t destReg = (opcode >> 9) & 7;

		const uint32_t value = ReadEa((opcode >> 3) & 7, opcode & 7, size);
		if (destMode == 0)
			SetD(destReg, size, value);
		else
			WriteMemory(ComputeEa(destMode, destReg, size), size, value);
		SetLogicFlags(value, size);
		m_Cycles += 4 + c_MoveDestCycles[size == Long][EaIndex(destMode, destReg)];
	}

	void M68000::OpMoveA(uint32_t opcode)
	{
		const uint32_t size = (opcode & 0x1000) ? Word : Long;
		const uint32_t value = ReadEa((opcode >> 3) & 7, opcode & 7, size);
		A((opcode >> 9) & 7) = SignExtend(value, size);
		m_Cycles += 4;
	}

	// ---------------------------------------------------------------------------------------
	// Line 4: miscellaneous
	// ---------------------------------------------------------------------------------------

	// NEGX, CLR, NEG, NOT. All four read the operand first (CLR's read is a 68000 quirk).
	void M68000::OpUnary(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t size = (opcode >> 6) & 3;
		const uint32_t dest = LoadOperand(mode, reg, size);

		uint32_t result;
		switch ((opcode >> 9) & 3)
		{
			case 0: result = SubWithFlags(dest, 0, (m_SR >> 4) & 1, size, true, true); break;
			case 1: result = 0; SetLogicFlags(0, size); break;
			case 2: result = SubWithFlags(dest, 0, 0, size, true, false); break;
			default: result = ~dest & c_Mask[size]; SetLogicFlags(result, size); break;
		}
		StoreOperand(mode, reg, size, result);
		if (mode == 0)
			m_Cycles += size == Long ? 6 : 4;
		else
			m_Cycles += size == Long ? 12 : 8;
	}

	// Not privileged on the 68000 (it became so on the 68010).
	void M68000::OpMoveFromSr(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		LoadOperand(mode, reg, Word);
		StoreOperand(mode, reg, Word, m_SR);
		m_Cycles += mode == 0 ? 6 : 8;
	}

	void M68000::OpMoveToCcr(uint32_t opcode)
	{
		const uint32_t value = ReadEa((opcode >> 3) & 7, opcode & 7, Word);
		SetCcr(value);
		m_Cycles += 12;
	}

	void M68000::OpMoveToSr(uint32_t opcode)
	{
		if (!RequirePrivilege())
			return;
		const uint32_t value = ReadEa((opcode >> 3) & 7, opcode & 7, Word);
		if (!m_Fault)
			SetSR(static_cast<uint16_t>(value));
		m_Cycles += 12;
	}

	void M68000::OpNbcd(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t dest = LoadOperand(mode, reg, Byte);
		StoreOperand(mode, reg, Byte, SubBcd(dest, 0));
		m_Cycles += mode == 0 ? 6 : 8;
	}

	void M68000::OpPea(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		Push32(ComputeEa(mode, reg, Long));
		m_Cycles += c_LeaCycles[EaIndex(mode, reg)] + 8;
	}

	void M68000::OpSwap(uint32_t opcode)
	{
		const uint32_t reg = opcode & 7;
		const uint32_t value = std::rotl(D(reg), 16);
		D(reg) = value;
		SetLogicFlags(value, Long);
		m_Cycles += 4;
	}

	void M68000::OpExt(uint32_t opcode)
	{
		const uint32_t reg = opcode & 7;
		if (opcode & 0x40)
		{
			D(reg) = SignExtend(D(reg), Word);
			SetLogicFlags(D(reg), Long);
		}
		else
		{
			SetD(reg, Word, SignExtend(D(reg), Byte));
			SetLogicFlags(D(reg), Word);
		}
		m_Cycles += 4;
	}

	void M68000::OpMovemToMemory(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t size = (opcode & 0x40) ? Long : Word;
		const uint32_t step = 1u << size;
		const uint32_t list = Fetch16();

		if (mode == 4)
		{
			// The list is reversed (bit 0 is A7) and registers are stored from A7 down to D0.
			// If the address register itself is in the list its initial value is written.
			uint32_t address = A(reg);
			for (uint32_t bit = 0; bit < 16; bit++)
			{
				if (list & (1u << bit))
				{
					address -= step;
					WriteMemory(address, size, m_R[15 - bit]);
				}
			}
			A(reg) = address;
		}
		else
		{
			uint32_t address = ComputeEa(mode, reg, size);
			for (uint32_t bit = 0; bit < 16; bit++)
			{
				if (list & (1u << bit))
				{
					WriteMemory(address, size, m_R[bit]);
					address += step;
				}
			}
		}
		m_Cycles += c_MovemToMemoryCycles[EaIndex(mode, reg)] + std::popcount(list) * (size == Long ? 8 : 4);
	}

	// Word transfers are sign extended into the whole register, for data registers too. The
	// real chip performs one extra read past the last operand; it is not issued here.
	void M68000::OpMovemToRegisters(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t size = (opcode & 0x40) ? Long : Word;
		const uint32_t step = 1u << size;
		const uint32_t list = Fetch16();

		uint32_t address = mode == 3 ? A(reg) : ComputeEa(mode, reg, size);
		for (uint32_t bit = 0; bit < 16; bit++)
		{
			if (list & (1u << bit))
			{
				m_R[bit] = SignExtend(ReadMemory(address, size), size);
				address += step;
			}
		}
		// With (An)+ the final address wins even when An was one of the registers loaded.
		if (mode == 3)
			A(reg) = address;
		m_Cycles += c_MovemToRegistersCycles[EaIndex(mode, reg)] + std::popcount(list) * (size == Long ? 8 : 4);
	}

	void M68000::OpTst(uint32_t opcode)
	{
		const uint32_t size = (opcode >> 6) & 3;
		SetLogicFlags(ReadEa((opcode >> 3) & 7, opcode & 7, size), size);
		m_Cycles += 4;
	}

	void M68000::OpTas(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t value = LoadOperand(mode, reg, Byte);
		SetLogicFlags(value, Byte);
		if (mode == 0)
		{
			SetD(reg, Byte, value | 0x80);
			m_Cycles += 4;
			return;
		}
		if (m_Bus.IsTasWriteEnabled())
			StoreOperand(mode, reg, Byte, value | 0x80);
		// The manual's 14+ counts the (An) calculation twice; the read-modify-write cycle
		// itself takes 10 clocks.
		m_Cycles += 10;
	}

	void M68000::OpTrap(uint32_t opcode)
	{
		RaiseException(32 + (opcode & 0xF), m_PC, 34);
	}

	void M68000::OpLink(uint32_t opcode)
	{
		const uint32_t reg = opcode & 7;
		const uint32_t displacement = SignExtend(Fetch16(), Word);
		// LINK A7 stacks the already decremented stack pointer.
		const uint32_t stack = A(7) - 4;
		const uint32_t value = reg == 7 ? stack : A(reg);
		A(7) = stack;
		Write32(stack, value);
		A(reg) = stack;
		A(7) = stack + displacement;
		m_Cycles += 16;
	}

	void M68000::OpUnlk(uint32_t opcode)
	{
		const uint32_t reg = opcode & 7;
		const uint32_t stack = A(reg);
		const uint32_t value = Read32(stack);
		A(7) = stack + 4;
		A(reg) = value;
		m_Cycles += 12;
	}

	void M68000::OpMoveUsp(uint32_t opcode)
	{
		if (!RequirePrivilege())
			return;
		if (opcode & 8)
			A(opcode & 7) = m_InactiveSP;
		else
			m_InactiveSP = A(opcode & 7);
		m_Cycles += 4;
	}

	void M68000::OpReset(uint32_t)
	{
		if (!RequirePrivilege())
			return;
		m_Bus.OnResetInstruction();
		m_Cycles += 132;
	}

	void M68000::OpNop(uint32_t)
	{
		m_Cycles += 4;
	}

	void M68000::OpStop(uint32_t)
	{
		if (!RequirePrivilege())
			return;
		SetSR(static_cast<uint16_t>(Fetch16()));
		m_Stopped = true;
		m_Cycles += 4;
	}

	void M68000::OpRte(uint32_t)
	{
		if (!RequirePrivilege())
			return;
		const uint32_t status = Pop16();
		const uint32_t address = Pop32();
		if (m_Fault)
			return;
		SetSR(static_cast<uint16_t>(status));
		m_PC = address;
		m_Cycles += 20;
	}

	void M68000::OpRts(uint32_t)
	{
		m_PC = Pop32();
		m_Cycles += 16;
	}

	void M68000::OpTrapv(uint32_t)
	{
		if (m_SR & c_FlagV)
			RaiseException(7, m_PC, 34);
		else
			m_Cycles += 4;
	}

	void M68000::OpRtr(uint32_t)
	{
		const uint32_t ccr = Pop16();
		m_PC = Pop32();
		SetCcr(ccr);
		m_Cycles += 20;
	}

	void M68000::OpJsr(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t target = ComputeEa(mode, reg, Long);
		Push32(m_PC);
		m_PC = target;
		m_Cycles += c_JmpCycles[EaIndex(mode, reg)] + 8;
	}

	void M68000::OpJmp(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		m_PC = ComputeEa(mode, reg, Long);
		m_Cycles += c_JmpCycles[EaIndex(mode, reg)];
	}

	// CHK traps when Dn.w is negative or greater than the bound. N is defined for the two
	// trapping cases; Z, V and C are officially undefined and are cleared here.
	void M68000::OpChk(uint32_t opcode)
	{
		const int32_t bound = static_cast<int16_t>(ReadEa((opcode >> 3) & 7, opcode & 7, Word));
		const int32_t value = static_cast<int16_t>(D((opcode >> 9) & 7));
		if (m_Fault)
			return;
		m_Cycles += 10;
		if (value < 0)
		{
			SetCcr((m_SR & c_FlagX) | c_FlagN);
			RaiseException(6, m_PC, 30);
		}
		else if (value > bound)
		{
			SetCcr(m_SR & c_FlagX);
			RaiseException(6, m_PC, 28);
		}
		else
		{
			SetCcr(m_SR & c_FlagX);
		}
	}

	void M68000::OpLea(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		A((opcode >> 9) & 7) = ComputeEa(mode, reg, Long);
		m_Cycles += c_LeaCycles[EaIndex(mode, reg)];
	}

	// ---------------------------------------------------------------------------------------
	// Lines 5-7: ADDQ/SUBQ, Scc, DBcc, branches, MOVEQ
	// ---------------------------------------------------------------------------------------

	void M68000::OpAddqSubq(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t size = (opcode >> 6) & 3;
		const bool subtract = (opcode & 0x100) != 0;
		uint32_t data = (opcode >> 9) & 7;
		if (data == 0)
			data = 8;

		if (mode == 1)
		{
			// The whole address register is used whatever the size, and no flags change.
			A(reg) = subtract ? A(reg) - data : A(reg) + data;
			m_Cycles += 8;
			return;
		}

		const uint32_t dest = LoadOperand(mode, reg, size);
		const uint32_t result = subtract ? SubWithFlags(data, dest, 0, size, true, false) : AddWithFlags(data, dest, 0, size, false);
		StoreOperand(mode, reg, size, result);
		if (mode == 0)
			m_Cycles += size == Long ? 8 : 4;
		else
			m_Cycles += size == Long ? 12 : 8;
	}

	void M68000::OpScc(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const bool condition = TestCondition((opcode >> 8) & 0xF);
		LoadOperand(mode, reg, Byte);
		StoreOperand(mode, reg, Byte, condition ? 0xFF : 0x00);
		if (mode == 0)
			m_Cycles += condition ? 6 : 4;
		else
			m_Cycles += 8;
	}

	void M68000::OpDbcc(uint32_t opcode)
	{
		const uint32_t base = m_PC;
		const uint32_t displacement = SignExtend(Fetch16(), Word);
		if (TestCondition((opcode >> 8) & 0xF))
		{
			m_Cycles += 12;
			return;
		}
		const uint32_t reg = opcode & 7;
		const uint32_t counter = (D(reg) - 1) & 0xFFFF;
		SetD(reg, Word, counter);
		if (counter == 0xFFFF)
		{
			m_Cycles += 14;
		}
		else
		{
			m_PC = base + displacement;
			m_Cycles += 10;
		}
	}

	// Bcc and BRA. An 8-bit displacement of zero selects the 16-bit form; $FF is an ordinary
	// displacement of -1 on the 68000 (the 32-bit form came with the 68020).
	void M68000::OpBcc(uint32_t opcode)
	{
		const uint32_t base = m_PC;
		const uint32_t shortDisplacement = opcode & 0xFF;
		const bool taken = TestCondition((opcode >> 8) & 0xF);
		if (shortDisplacement == 0)
		{
			const uint32_t displacement = SignExtend(Fetch16(), Word);
			if (taken)
				m_PC = base + displacement;
			m_Cycles += taken ? 10 : 12;
		}
		else
		{
			if (taken)
				m_PC = base + SignExtend(shortDisplacement, Byte);
			m_Cycles += taken ? 10 : 8;
		}
	}

	void M68000::OpBsr(uint32_t opcode)
	{
		const uint32_t base = m_PC;
		uint32_t displacement = SignExtend(opcode & 0xFF, Byte);
		if (displacement == 0)
			displacement = SignExtend(Fetch16(), Word);
		Push32(m_PC);
		m_PC = base + displacement;
		m_Cycles += 18;
	}

	void M68000::OpMoveq(uint32_t opcode)
	{
		const uint32_t value = SignExtend(opcode & 0xFF, Byte);
		D((opcode >> 9) & 7) = value;
		SetLogicFlags(value, Long);
		m_Cycles += 4;
	}

	// ---------------------------------------------------------------------------------------
	// Lines 8, 9, B, C, D: two-operand arithmetic and logic
	// ---------------------------------------------------------------------------------------

	// OR, SUB, CMP, AND, ADD with a data register destination.
	void M68000::OpAluToRegister(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t size = (opcode >> 6) & 3;
		const uint32_t destReg = (opcode >> 9) & 7;
		const uint32_t line = opcode >> 12;

		const uint32_t source = ReadEa(mode, reg, size);
		const uint32_t dest = D(destReg) & c_Mask[size];
		// Long operations take two extra clocks when the source needs no memory read.
		const bool quickSource = mode < 2 || (mode == 7 && reg == 4);

		if (line == 0xB)
		{
			SubWithFlags(source, dest, 0, size, false, false);
			m_Cycles += size == Long ? 6 : 4;
			return;
		}

		uint32_t result;
		switch (line)
		{
			case 0x8: result = dest | source; SetLogicFlags(result, size); break;
			case 0x9: result = SubWithFlags(source, dest, 0, size, true, false); break;
			case 0xC: result = dest & source; SetLogicFlags(result, size); break;
			default: result = AddWithFlags(source, dest, 0, size, false); break;
		}
		SetD(destReg, size, result);
		if (size == Long)
			m_Cycles += quickSource ? 8 : 6;
		else
			m_Cycles += 4;
	}

	// OR, SUB, EOR, AND, ADD with a data register source. Only EOR can target a data register.
	void M68000::OpAluToMemory(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t size = (opcode >> 6) & 3;
		const uint32_t source = D((opcode >> 9) & 7) & c_Mask[size];
		const uint32_t dest = LoadOperand(mode, reg, size);

		uint32_t result;
		switch (opcode >> 12)
		{
			case 0x8: result = dest | source; SetLogicFlags(result, size); break;
			case 0x9: result = SubWithFlags(source, dest, 0, size, true, false); break;
			case 0xB: result = dest ^ source; SetLogicFlags(result, size); break;
			case 0xC: result = dest & source; SetLogicFlags(result, size); break;
			default: result = AddWithFlags(source, dest, 0, size, false); break;
		}
		StoreOperand(mode, reg, size, result);
		if (mode == 0)
			m_Cycles += size == Long ? 8 : 4;
		else
			m_Cycles += size == Long ? 12 : 8;
	}

	// SUBA, CMPA, ADDA. Word sources are sign extended and the full register takes part.
	void M68000::OpAddressArithmetic(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t size = (opcode & 0x100) ? Long : Word;
		const uint32_t destReg = (opcode >> 9) & 7;
		const uint32_t source = SignExtend(ReadEa(mode, reg, size), size);
		const uint32_t line = opcode >> 12;

		if (line == 0xB)
		{
			SubWithFlags(source, A(destReg), 0, Long, false, false);
			m_Cycles += 6;
			return;
		}
		if (line == 0x9)
			A(destReg) -= source;
		else
			A(destReg) += source;

		const bool quickSource = mode < 2 || (mode == 7 && reg == 4);
		if (size == Long)
			m_Cycles += quickSource ? 8 : 6;
		else
			m_Cycles += 8;
	}

	void M68000::OpAddxSubx(uint32_t opcode)
	{
		const uint32_t size = (opcode >> 6) & 3;
		const uint32_t sourceReg = opcode & 7;
		const uint32_t destReg = (opcode >> 9) & 7;
		const bool subtract = (opcode >> 12) == 0x9;
		const uint32_t extend = (m_SR >> 4) & 1;

		if (opcode & 8)
		{
			const uint32_t source = ReadMemory(ComputeEa(4, sourceReg, size), size);
			const uint32_t address = ComputeEa(4, destReg, size);
			const uint32_t dest = ReadMemory(address, size);
			const uint32_t result = subtract ? SubWithFlags(source, dest, extend, size, true, true) : AddWithFlags(source, dest, extend, size, true);
			WriteMemory(address, size, result);
			m_Cycles += size == Long ? 30 : 18;
		}
		else
		{
			const uint32_t source = D(sourceReg) & c_Mask[size];
			const uint32_t dest = D(destReg) & c_Mask[size];
			const uint32_t result = subtract ? SubWithFlags(source, dest, extend, size, true, true) : AddWithFlags(source, dest, extend, size, true);
			SetD(destReg, size, result);
			m_Cycles += size == Long ? 8 : 4;
		}
	}

	void M68000::OpCmpm(uint32_t opcode)
	{
		const uint32_t size = (opcode >> 6) & 3;
		const uint32_t source = ReadMemory(ComputeEa(3, opcode & 7, size), size);
		const uint32_t dest = ReadMemory(ComputeEa(3, (opcode >> 9) & 7, size), size);
		SubWithFlags(source, dest, 0, size, false, false);
		m_Cycles += size == Long ? 20 : 12;
	}

	void M68000::OpAbcdSbcd(uint32_t opcode)
	{
		const uint32_t sourceReg = opcode & 7;
		const uint32_t destReg = (opcode >> 9) & 7;
		const bool add = (opcode >> 12) == 0xC;

		if (opcode & 8)
		{
			const uint32_t source = Read8(ComputeEa(4, sourceReg, Byte));
			const uint32_t address = ComputeEa(4, destReg, Byte);
			const uint32_t dest = Read8(address);
			Write8(address, add ? AddBcd(source, dest) : SubBcd(source, dest));
			m_Cycles += 18;
		}
		else
		{
			const uint32_t source = D(sourceReg) & 0xFF;
			const uint32_t dest = D(destReg) & 0xFF;
			SetD(destReg, Byte, add ? AddBcd(source, dest) : SubBcd(source, dest));
			m_Cycles += 6;
		}
	}

	// On overflow the destination is left alone and V and N are set (C is always cleared);
	// Motorola calls N and Z undefined in that case.
	void M68000::OpDivu(uint32_t opcode)
	{
		const uint32_t destReg = (opcode >> 9) & 7;
		const uint32_t divisor = ReadEa((opcode >> 3) & 7, opcode & 7, Word);
		if (m_Fault)
			return;
		const uint32_t dividend = D(destReg);

		if (divisor == 0)
		{
			SetCcr(m_SR & ~c_FlagC);
			RaiseException(5, m_PC, 38);
			return;
		}

		const uint32_t quotient = dividend / divisor;
		if (quotient > 0xFFFF)
		{
			SetCcr((m_SR & c_FlagX) | c_FlagV | c_FlagN);
			m_Cycles += 10;
			return;
		}

		const uint32_t remainder = dividend % divisor;
		D(destReg) = (remainder << 16) | quotient;
		SetLogicFlags(quotient, Word);
		m_Cycles += DivuCycles(dividend, divisor);
	}

	void M68000::OpDivs(uint32_t opcode)
	{
		const uint32_t destReg = (opcode >> 9) & 7;
		const int32_t divisor = static_cast<int16_t>(ReadEa((opcode >> 3) & 7, opcode & 7, Word));
		if (m_Fault)
			return;
		const int32_t dividend = static_cast<int32_t>(D(destReg));

		if (divisor == 0)
		{
			SetCcr(m_SR & ~c_FlagC);
			RaiseException(5, m_PC, 38);
			return;
		}

		m_Cycles += DivsCycles(dividend, divisor);
		// 64-bit arithmetic so that -2^31 / -1 is an ordinary overflow rather than a host trap.
		const int64_t quotient = static_cast<int64_t>(dividend) / divisor;
		const int64_t remainder = static_cast<int64_t>(dividend) % divisor;
		if (quotient < -32768 || quotient > 32767)
		{
			SetCcr((m_SR & c_FlagX) | c_FlagV | c_FlagN);
			return;
		}

		D(destReg) = (static_cast<uint32_t>(remainder & 0xFFFF) << 16) | static_cast<uint32_t>(quotient & 0xFFFF);
		SetLogicFlags(static_cast<uint32_t>(quotient), Word);
	}

	// 38 clocks plus two for every one bit in the source.
	void M68000::OpMulu(uint32_t opcode)
	{
		const uint32_t destReg = (opcode >> 9) & 7;
		const uint32_t source = ReadEa((opcode >> 3) & 7, opcode & 7, Word);
		const uint32_t result = source * (D(destReg) & 0xFFFF);
		D(destReg) = result;
		SetLogicFlags(result, Long);
		m_Cycles += 38 + 2 * std::popcount(source);
	}

	// 38 clocks plus two for every 01 or 10 pair in the source with a zero appended below it
	// (the microcode is a Booth multiplier).
	void M68000::OpMuls(uint32_t opcode)
	{
		const uint32_t destReg = (opcode >> 9) & 7;
		const uint32_t source = ReadEa((opcode >> 3) & 7, opcode & 7, Word);
		const int32_t product = static_cast<int32_t>(static_cast<int16_t>(source)) * static_cast<int32_t>(static_cast<int16_t>(D(destReg)));
		const uint32_t result = static_cast<uint32_t>(product);
		D(destReg) = result;
		SetLogicFlags(result, Long);
		m_Cycles += 38 + 2 * std::popcount((source ^ (source << 1)) & 0xFFFF);
	}

	void M68000::OpExg(uint32_t opcode)
	{
		const uint32_t x = (opcode >> 9) & 7;
		const uint32_t y = opcode & 7;
		switch ((opcode >> 3) & 0x1F)
		{
			case 0x08: std::swap(D(x), D(y)); break;
			case 0x09: std::swap(A(x), A(y)); break;
			default: std::swap(D(x), A(y)); break;
		}
		m_Cycles += 6;
	}

	// ---------------------------------------------------------------------------------------
	// Line E: shifts and rotates
	// ---------------------------------------------------------------------------------------

	void M68000::OpShiftRegister(uint32_t opcode)
	{
		const uint32_t reg = opcode & 7;
		const uint32_t size = (opcode >> 6) & 3;
		uint32_t count = (opcode >> 9) & 7;
		if (opcode & 0x20)
			count = D(count) & 63;
		else if (count == 0)
			count = 8;

		const uint32_t result = Shift((opcode >> 3) & 3, (opcode & 0x100) != 0, size, D(reg) & c_Mask[size], count);
		SetD(reg, size, result);
		m_Cycles += (size == Long ? 8 : 6) + 2 * static_cast<int32_t>(count);
	}

	void M68000::OpShiftMemory(uint32_t opcode)
	{
		const uint32_t mode = (opcode >> 3) & 7;
		const uint32_t reg = opcode & 7;
		const uint32_t value = LoadOperand(mode, reg, Word);
		StoreOperand(mode, reg, Word, Shift((opcode >> 9) & 3, (opcode & 0x100) != 0, Word, value, 1));
		m_Cycles += 8;
	}

}
