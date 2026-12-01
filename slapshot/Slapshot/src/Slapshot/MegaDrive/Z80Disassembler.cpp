#include "Slapshot/MegaDrive/Z80Disassembler.h"

#include <format>

namespace Slapshot::MegaDrive {

	namespace {
		constexpr const char* c_Registers[8] = { "b", "c", "d", "e", "h", "l", "(hl)", "a" };
		constexpr const char* c_Conditions[8] = { "nz", "z", "nc", "c", "po", "pe", "p", "m" };
		constexpr const char* c_Arithmetic[8] = { "add a,", "adc a,", "sub ", "sbc a,", "and ", "xor ", "or ", "cp " };
		constexpr const char* c_Shifts[8] = { "rlc", "rrc", "rl", "rr", "sla", "sra", "sll", "srl" };
		constexpr const char* c_AccumulatorOps[8] = { "rlca", "rrca", "rla", "rra", "daa", "cpl", "scf", "ccf" };
		constexpr const char* c_BlockOps[4][4] = {
			{ "ldi", "cpi", "ini", "outi" },
			{ "ldd", "cpd", "ind", "outd" },
			{ "ldir", "cpir", "inir", "otir" },
			{ "lddr", "cpdr", "indr", "otdr" },
		};

		// Sequential reader over the caller's memory that counts what it consumes.
		class Reader
		{
		public:
			Reader(const std::function<uint8_t(uint16_t)>& readByte, uint16_t address)
				: m_ReadByte(readByte), m_Start(address)
			{
			}

			uint8_t Peek() const { return m_ReadByte(static_cast<uint16_t>(m_Start + m_Length)); }
			uint8_t Byte() { return m_ReadByte(static_cast<uint16_t>(m_Start + m_Length++)); }

			uint16_t Word()
			{
				const uint8_t low = Byte();
				return static_cast<uint16_t>(low | (Byte() << 8));
			}

			// Address of the next unread byte.
			uint16_t Address() const { return static_cast<uint16_t>(m_Start + m_Length); }
			uint32_t Length() const { return m_Length; }
		private:
			const std::function<uint8_t(uint16_t)>& m_ReadByte;
			uint16_t m_Start;
			uint32_t m_Length = 0;
		};

		// Which register a DD/FD prefix has put in HL's place; null when there is no prefix.
		struct IndexContext
		{
			const char* Name = nullptr;	// "ix" or "iy"

			const char* Pair() const { return Name ? Name : "hl"; }
		};

		std::string Hex8(uint8_t value) { return std::format("${:02x}", value); }
		std::string Hex16(uint16_t value) { return std::format("${:04x}", value); }

		std::string IndexedOperand(const IndexContext& index, uint8_t displacement)
		{
			const int32_t offset = static_cast<int8_t>(displacement);
			if (offset < 0)
				return std::format("({}-${:02x})", index.Name, -offset);
			return std::format("({}+${:02x})", index.Name, offset);
		}

		// The (HL) operand, which becomes (IX+d) under a prefix and then consumes a displacement.
		std::string MemoryOperand(Reader& reader, const IndexContext& index)
		{
			if (!index.Name)
				return "(hl)";
			return IndexedOperand(index, reader.Byte());
		}

		// An 8-bit register; H and L become the index register halves under a prefix.
		std::string Register(uint8_t code, const IndexContext& index)
		{
			if (index.Name && (code == 4 || code == 5))
				return std::format("{}{}", index.Name, code == 4 ? 'h' : 'l');
			return c_Registers[code];
		}

		const char* RegisterPair(uint8_t code, const IndexContext& index)
		{
			static constexpr const char* c_Pairs[4] = { "bc", "de", "hl", "sp" };
			return code == 2 ? index.Pair() : c_Pairs[code];
		}

		const char* StackPair(uint8_t code, const IndexContext& index)
		{
			static constexpr const char* c_Pairs[4] = { "bc", "de", "hl", "af" };
			return code == 2 ? index.Pair() : c_Pairs[code];
		}

		std::string RelativeTarget(Reader& reader)
		{
			const int8_t displacement = static_cast<int8_t>(reader.Byte());
			return Hex16(static_cast<uint16_t>(reader.Address() + displacement));
		}

		std::string DisassembleCB(Reader& reader)
		{
			const uint8_t opcode = reader.Byte();
			const uint8_t y = (opcode >> 3) & 7;
			const char* operand = c_Registers[opcode & 7];
			switch (opcode >> 6)
			{
				case 0: return std::format("{} {}", c_Shifts[y], operand);
				case 1: return std::format("bit {},{}", y, operand);
				case 2: return std::format("res {},{}", y, operand);
				default: return std::format("set {},{}", y, operand);
			}
		}

		std::string DisassembleIndexedCB(Reader& reader, const IndexContext& index)
		{
			const std::string operand = IndexedOperand(index, reader.Byte());
			const uint8_t opcode = reader.Byte();
			const uint8_t y = (opcode >> 3) & 7;
			const uint8_t z = opcode & 7;
			// Except for BIT, a register field other than 6 names an extra destination.
			const std::string copy = z == 6 ? std::string() : std::format(",{}", c_Registers[z]);
			switch (opcode >> 6)
			{
				case 0: return std::format("{} {}{}", c_Shifts[y], operand, copy);
				case 1: return std::format("bit {},{}", y, operand);
				case 2: return std::format("res {},{}{}", y, operand, copy);
				default: return std::format("set {},{}{}", y, operand, copy);
			}
		}

		std::string DisassembleED(Reader& reader)
		{
			const uint8_t opcode = reader.Byte();
			const uint8_t y = (opcode >> 3) & 7;
			const uint8_t z = opcode & 7;
			const IndexContext none;

			if ((opcode & 0xC0) == 0x40)
			{
				switch (z)
				{
					case 0: return y == 6 ? "in (c)" : std::format("in {},(c)", c_Registers[y]);
					case 1: return y == 6 ? "out (c),0" : std::format("out (c),{}", c_Registers[y]);
					case 2: return std::format("{} hl,{}", (y & 1) ? "adc" : "sbc", RegisterPair(y >> 1, none));
					case 3:
					{
						const std::string address = Hex16(reader.Word());
						if (y & 1)
							return std::format("ld {},({})", RegisterPair(y >> 1, none), address);
						return std::format("ld ({}),{}", address, RegisterPair(y >> 1, none));
					}
					case 4: return "neg";
					case 5: return y == 1 ? "reti" : "retn";
					case 6:
					{
						static constexpr const char* c_Modes[4] = { "im 0", "im 0", "im 1", "im 2" };
						return c_Modes[y & 3];
					}
					default:
					{
						static constexpr const char* c_Miscellaneous[6] = { "ld i,a", "ld r,a", "ld a,i", "ld a,r", "rrd", "rld" };
						if (y < 6)
							return c_Miscellaneous[y];
						break;
					}
				}
			}
			else if ((opcode & 0xE4) == 0xA0)
			{
				return c_BlockOps[y - 4][z];
			}

			return std::format("db $ed,{}", Hex8(opcode));
		}

		std::string DisassembleMain(Reader& reader, const IndexContext& index)
		{
			const uint8_t opcode = reader.Byte();
			const uint8_t y = (opcode >> 3) & 7;
			const uint8_t z = opcode & 7;
			const uint8_t p = y >> 1;
			const bool q = (y & 1) != 0;

			switch (opcode >> 6)
			{
				case 0:
				{
					switch (z)
					{
						case 0:
						{
							switch (y)
							{
								case 0: return "nop";
								case 1: return "ex af,af'";
								case 2: return "djnz " + RelativeTarget(reader);
								case 3: return "jr " + RelativeTarget(reader);
								default: return std::format("jr {},{}", c_Conditions[y - 4], RelativeTarget(reader));
							}
						}
						case 1:
						{
							if (q)
								return std::format("add {},{}", index.Pair(), RegisterPair(p, index));
							return std::format("ld {},{}", RegisterPair(p, index), Hex16(reader.Word()));
						}
						case 2:
						{
							switch (y)
							{
								case 0: return "ld (bc),a";
								case 1: return "ld a,(bc)";
								case 2: return "ld (de),a";
								case 3: return "ld a,(de)";
								case 4: return std::format("ld ({}),{}", Hex16(reader.Word()), index.Pair());
								case 5: return std::format("ld {},({})", index.Pair(), Hex16(reader.Word()));
								case 6: return std::format("ld ({}),a", Hex16(reader.Word()));
								default: return std::format("ld a,({})", Hex16(reader.Word()));
							}
						}
						case 3: return std::format("{} {}", q ? "dec" : "inc", RegisterPair(p, index));
						case 4:
						case 5:
						{
							const std::string operand = y == 6 ? MemoryOperand(reader, index) : Register(y, index);
							return std::format("{} {}", z == 4 ? "inc" : "dec", operand);
						}
						case 6:
						{
							const std::string operand = y == 6 ? MemoryOperand(reader, index) : Register(y, index);
							return std::format("ld {},{}", operand, Hex8(reader.Byte()));
						}
						default: return c_AccumulatorOps[y];
					}
				}
				case 1:
				{
					if (opcode == 0x76)
						return "halt";
					// A memory operand uses the real H/L for the other side even under a prefix.
					if (y == 6)
					{
						const std::string target = MemoryOperand(reader, index);
						return std::format("ld {},{}", target, c_Registers[z]);
					}
					if (z == 6)
						return std::format("ld {},{}", c_Registers[y], MemoryOperand(reader, index));
					return std::format("ld {},{}", Register(y, index), Register(z, index));
				}
				case 2:
				{
					const std::string operand = z == 6 ? MemoryOperand(reader, index) : Register(z, index);
					return c_Arithmetic[y] + operand;
				}
				default:
					break;
			}

			switch (z)
			{
				case 0: return std::format("ret {}", c_Conditions[y]);
				case 1:
				{
					if (!q)
						return std::format("pop {}", StackPair(p, index));
					switch (p)
					{
						case 0: return "ret";
						case 1: return "exx";
						case 2: return std::format("jp ({})", index.Pair());
						default: return std::format("ld sp,{}", index.Pair());
					}
				}
				case 2: return std::format("jp {},{}", c_Conditions[y], Hex16(reader.Word()));
				case 3:
				{
					switch (y)
					{
						case 0: return "jp " + Hex16(reader.Word());
						case 1: return DisassembleCB(reader);
						case 2: return std::format("out ({}),a", Hex8(reader.Byte()));
						case 3: return std::format("in a,({})", Hex8(reader.Byte()));
						case 4: return std::format("ex (sp),{}", index.Pair());
						case 5: return "ex de,hl";
						case 6: return "di";
						default: return "ei";
					}
				}
				case 4: return std::format("call {},{}", c_Conditions[y], Hex16(reader.Word()));
				case 5:
				{
					if (!q)
						return std::format("push {}", StackPair(p, index));
					// 0xDD, 0xED and 0xFD are handled by the caller.
					return "call " + Hex16(reader.Word());
				}
				case 6: return c_Arithmetic[y] + Hex8(reader.Byte());
				default: return "rst " + Hex8(static_cast<uint8_t>(y * 8));
			}
		}
	}

	Z80Instruction DisassembleZ80(const std::function<uint8_t(uint16_t)>& readByte, uint16_t address)
	{
		Reader reader(readByte, address);
		Z80Instruction instruction;

		const uint8_t first = reader.Peek();
		if (first == 0xED)
		{
			reader.Byte();
			instruction.Text = DisassembleED(reader);
		}
		else if (first == 0xDD || first == 0xFD)
		{
			reader.Byte();
			const IndexContext index{ first == 0xDD ? "ix" : "iy" };
			const uint8_t second = reader.Peek();
			if (second == 0xDD || second == 0xFD || second == 0xED)
			{
				// The prefix has no effect on what follows; the next instruction starts there.
				instruction.Text = "db " + Hex8(first);
			}
			else if (second == 0xCB)
			{
				reader.Byte();
				instruction.Text = DisassembleIndexedCB(reader, index);
			}
			else
			{
				instruction.Text = DisassembleMain(reader, index);
			}
		}
		else
		{
			instruction.Text = DisassembleMain(reader, IndexContext());
		}

		instruction.Length = reader.Length();
		return instruction;
	}

}
