#include "Slapshot/MegaDrive/M68000Disassembler.h"

#include <format>

namespace Slapshot::MegaDrive {

	namespace {
		constexpr uint32_t Byte = 0;
		constexpr uint32_t Word = 1;
		constexpr uint32_t Long = 2;

		// Addressing mode sets, one bit per mode in the order Dn, An, (An), (An)+, -(An),
		// d16(An), d8(An,Xn), abs.w, abs.l, d16(PC), d8(PC,Xn), #imm.
		constexpr uint32_t c_All = 0xFFF;
		constexpr uint32_t c_Data = 0xFFD;
		constexpr uint32_t c_DataAlterable = 0x1FD;
		constexpr uint32_t c_MemoryAlterable = 0x1FC;
		constexpr uint32_t c_Alterable = 0x1FF;
		constexpr uint32_t c_Control = 0x7E4;
		constexpr uint32_t c_ControlAlterable = 0x1E4;
		constexpr uint32_t c_PostIncrement = 0x008;
		constexpr uint32_t c_PreDecrement = 0x010;
		constexpr uint32_t c_Immediate = 0x800;

		constexpr const char* c_SizeSuffix[3] = { ".b", ".w", ".l" };
		constexpr const char* c_Conditions[16] = { "t", "f", "hi", "ls", "cc", "cs", "ne", "eq", "vc", "vs", "pl", "mi", "ge", "lt", "gt", "le" };

		std::string DataRegister(uint32_t index)
		{
			return std::format("d{}", index);
		}

		std::string AddressRegister(uint32_t index)
		{
			return index == 7 ? std::string("sp") : std::format("a{}", index);
		}

		std::string SignedHex(int32_t value)
		{
			return value < 0 ? std::format("-${:X}", -static_cast<int64_t>(value)) : std::format("${:X}", value);
		}

		class Decoder
		{
		public:
			Decoder(const std::function<uint16_t(uint32_t)>& readWord, uint32_t address)
				: m_ReadWord(readWord), m_Address(address), m_Cursor(address)
			{
			}

			M68000Instruction Run()
			{
				m_Opcode = Next();
				if (!Decode())
				{
					m_Cursor = m_Address + 2;
					m_Mnemonic = "dc.w";
					m_Operands = std::format("${:04X}", m_Opcode);
				}

				M68000Instruction instruction;
				instruction.Length = m_Cursor - m_Address;
				if (m_Operands.empty())
					instruction.Text = m_Mnemonic;
				else
					instruction.Text = std::format("{:<7} {}", m_Mnemonic, m_Operands);
				return instruction;
			}

		private:
			uint32_t Next()
			{
				const uint32_t word = m_ReadWord(m_Cursor & 0xFFFFFE);
				m_Cursor += 2;
				return word;
			}

			uint32_t NextLong()
			{
				const uint32_t high = Next();
				return (high << 16) | Next();
			}

			bool Valid(uint32_t mode, uint32_t reg, uint32_t allowed) const
			{
				const uint32_t index = mode < 7 ? mode : 7 + reg;
				return index < 12 && ((allowed >> index) & 1) != 0;
			}

			bool Set(const std::string& mnemonic, const std::string& operands = {})
			{
				m_Mnemonic = mnemonic;
				m_Operands = operands;
				return true;
			}

			std::string Immediate(uint32_t size)
			{
				if (size == Long)
					return std::format("#${:08X}", NextLong());
				if (size == Word)
					return std::format("#${:04X}", Next());
				return std::format("#${:02X}", Next() & 0xFF);
			}

			std::string Indexed(const std::string& base, const std::string& baseRegister, uint32_t extension)
			{
				const uint32_t index = (extension >> 12) & 7;
				const std::string indexRegister = (extension & 0x8000) ? AddressRegister(index) : DataRegister(index);
				return std::format("{}({},{}.{})", base, baseRegister, indexRegister, (extension & 0x800) ? "l" : "w");
			}

			// Formats the operand and consumes its extension words. The mode must be valid.
			std::string Ea(uint32_t mode, uint32_t reg, uint32_t size)
			{
				switch (mode)
				{
					case 0: return DataRegister(reg);
					case 1: return AddressRegister(reg);
					case 2: return std::format("({})", AddressRegister(reg));
					case 3: return std::format("({})+", AddressRegister(reg));
					case 4: return std::format("-({})", AddressRegister(reg));
					case 5: return std::format("{}({})", SignedHex(static_cast<int16_t>(Next())), AddressRegister(reg));
					case 6:
					{
						const uint32_t extension = Next();
						return Indexed(SignedHex(static_cast<int8_t>(extension)), AddressRegister(reg), extension);
					}
					default: break;
				}
				switch (reg)
				{
					case 0:
					{
						const uint32_t value = Next();
						return (value & 0x8000) ? std::format("($FFFF{:04X}).w", value) : std::format("(${:04X}).w", value);
					}
					case 1: return std::format("(${:08X}).l", NextLong());
					case 2:
					{
						const uint32_t base = m_Cursor;
						const uint32_t target = base + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(Next())));
						return std::format("${:06X}(pc)", target & 0xFFFFFF);
					}
					case 3:
					{
						const uint32_t base = m_Cursor;
						const uint32_t extension = Next();
						const uint32_t target = base + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(extension)));
						return Indexed(std::format("${:06X}", target & 0xFFFFFF), "pc", extension);
					}
					default: return Immediate(size);
				}
			}

			std::string BranchTarget(uint32_t base, int32_t displacement) const
			{
				return std::format("${:06X}", (base + static_cast<uint32_t>(displacement)) & 0xFFFFFF);
			}

			static std::string RegisterList(uint32_t list)
			{
				// Bit 0 is D0 ... bit 15 is A7. Runs of three or more become ranges.
				std::string text;
				for (uint32_t group = 0; group < 2; group++)
				{
					uint32_t index = 0;
					while (index < 8)
					{
						if (!(list & (1u << (group * 8 + index))))
						{
							index++;
							continue;
						}
						uint32_t last = index;
						while (last + 1 < 8 && (list & (1u << (group * 8 + last + 1))))
							last++;
						const auto name = [group](uint32_t i) { return std::format("{}{}", group ? "a" : "d", i); };
						if (!text.empty())
							text += "/";
						text += name(index);
						if (last > index)
							text += (last == index + 1 ? "/" : "-") + name(last);
						index = last + 1;
					}
				}
				return text.empty() ? std::string("#0") : text;
			}

			bool Decode()
			{
				const uint32_t opcode = m_Opcode;
				const uint32_t mode = (opcode >> 3) & 7;
				const uint32_t reg = opcode & 7;
				const uint32_t size = (opcode >> 6) & 3;
				const uint32_t rx = (opcode >> 9) & 7;
				const bool bit8 = (opcode & 0x100) != 0;
				const auto valid = [this, mode, reg](uint32_t allowed) { return Valid(mode, reg, allowed); };

				switch (opcode >> 12)
				{
					case 0x0: return DecodeLine0();
					case 0x1: case 0x2: case 0x3:
					{
						const uint32_t moveSize = (opcode >> 12) == 1 ? Byte : (opcode >> 12) == 3 ? Word : Long;
						const uint32_t destMode = (opcode >> 6) & 7;
						if (!valid(moveSize == Byte ? c_Data : c_All))
							return false;
						if (destMode == 1)
						{
							if (moveSize == Byte)
								return false;
							const std::string source = Ea(mode, reg, moveSize);
							return Set(std::string("movea") + c_SizeSuffix[moveSize], source + "," + AddressRegister(rx));
						}
						if (!Valid(destMode, rx, c_DataAlterable))
							return false;
						const std::string source = Ea(mode, reg, moveSize);
						return Set(std::string("move") + c_SizeSuffix[moveSize], source + "," + Ea(destMode, rx, moveSize));
					}
					case 0x4: return DecodeLine4();
					case 0x5:
					{
						if (size == 3)
						{
							const char* condition = c_Conditions[(opcode >> 8) & 0xF];
							if (mode == 1)
							{
								const uint32_t base = m_Cursor;
								const int32_t displacement = static_cast<int16_t>(Next());
								return Set(std::string("db") + condition, DataRegister(reg) + "," + BranchTarget(base, displacement));
							}
							if (!valid(c_DataAlterable))
								return false;
							return Set(std::string("s") + condition, Ea(mode, reg, Byte));
						}
						if (!valid(size == Byte ? c_DataAlterable : c_Alterable))
							return false;
						return Set(std::string(bit8 ? "subq" : "addq") + c_SizeSuffix[size], std::format("#{},{}", rx ? rx : 8, Ea(mode, reg, size)));
					}
					case 0x6:
					{
						const uint32_t condition = (opcode >> 8) & 0xF;
						const std::string name = condition == 0 ? "bra" : condition == 1 ? "bsr" : std::string("b") + c_Conditions[condition];
						const uint32_t base = m_Cursor;
						if ((opcode & 0xFF) == 0)
							return Set(name + ".w", BranchTarget(base, static_cast<int16_t>(Next())));
						return Set(name + ".s", BranchTarget(base, static_cast<int8_t>(opcode)));
					}
					case 0x7:
						if (bit8)
							return false;
						return Set("moveq", "#" + SignedHex(static_cast<int8_t>(opcode)) + "," + DataRegister(rx));
					case 0x8: case 0xC:
					{
						const bool isAnd = (opcode >> 12) == 0xC;
						if (size == 3)
						{
							if (!valid(c_Data))
								return false;
							const char* name = isAnd ? (bit8 ? "muls.w" : "mulu.w") : (bit8 ? "divs.w" : "divu.w");
							return Set(name, Ea(mode, reg, Word) + "," + DataRegister(rx));
						}
						if (bit8 && mode < 2)
						{
							if (size == 0)
							{
								const char* name = isAnd ? "abcd" : "sbcd";
								if (mode == 0)
									return Set(name, DataRegister(reg) + "," + DataRegister(rx));
								return Set(name, std::format("-({}),-({})", AddressRegister(reg), AddressRegister(rx)));
							}
							if (!isAnd)
								return false;
							if (size == 1)
							{
								if (mode == 0)
									return Set("exg", DataRegister(rx) + "," + DataRegister(reg));
								return Set("exg", AddressRegister(rx) + "," + AddressRegister(reg));
							}
							if (mode == 1)
								return Set("exg", DataRegister(rx) + "," + AddressRegister(reg));
							return false;
						}
						const std::string name = std::string(isAnd ? "and" : "or") + c_SizeSuffix[size];
						if (bit8)
						{
							if (!valid(c_MemoryAlterable))
								return false;
							return Set(name, DataRegister(rx) + "," + Ea(mode, reg, size));
						}
						if (!valid(c_Data))
							return false;
						return Set(name, Ea(mode, reg, size) + "," + DataRegister(rx));
					}
					case 0x9: case 0xB: case 0xD:
					{
						const uint32_t line = opcode >> 12;
						const char* base = line == 0x9 ? "sub" : line == 0xB ? "cmp" : "add";
						if (size == 3)
						{
							if (!valid(c_All))
								return false;
							const uint32_t addressSize = bit8 ? Long : Word;
							return Set(std::string(base) + "a" + c_SizeSuffix[addressSize], Ea(mode, reg, addressSize) + "," + AddressRegister(rx));
						}
						if (bit8)
						{
							if (line == 0xB)
							{
								if (mode == 1)
									return Set(std::string("cmpm") + c_SizeSuffix[size], std::format("({})+,({})+", AddressRegister(reg), AddressRegister(rx)));
								if (!valid(c_DataAlterable))
									return false;
								return Set(std::string("eor") + c_SizeSuffix[size], DataRegister(rx) + "," + Ea(mode, reg, size));
							}
							if (mode == 0)
								return Set(std::string(base) + "x" + c_SizeSuffix[size], DataRegister(reg) + "," + DataRegister(rx));
							if (mode == 1)
								return Set(std::string(base) + "x" + c_SizeSuffix[size], std::format("-({}),-({})", AddressRegister(reg), AddressRegister(rx)));
							if (!valid(c_MemoryAlterable))
								return false;
							return Set(std::string(base) + c_SizeSuffix[size], DataRegister(rx) + "," + Ea(mode, reg, size));
						}
						if (!valid(size == Byte ? c_Data : c_All))
							return false;
						return Set(std::string(base) + c_SizeSuffix[size], Ea(mode, reg, size) + "," + DataRegister(rx));
					}
					case 0xE:
					{
						static constexpr const char* c_Shifts[4] = { "as", "ls", "rox", "ro" };
						const char* direction = bit8 ? "l" : "r";
						if (size == 3)
						{
							if ((opcode & 0x800) || !valid(c_MemoryAlterable))
								return false;
							return Set(std::string(c_Shifts[rx & 3]) + direction + ".w", Ea(mode, reg, Word));
						}
						const std::string name = std::string(c_Shifts[(opcode >> 3) & 3]) + direction + c_SizeSuffix[size];
						if (opcode & 0x20)
							return Set(name, DataRegister(rx) + "," + DataRegister(reg));
						return Set(name, std::format("#{},{}", rx ? rx : 8, DataRegister(reg)));
					}
					default:
						// Line A and line F: unimplemented instruction traps.
						return false;
				}
			}

			bool DecodeLine0()
			{
				static constexpr const char* c_Bits[4] = { "btst", "bchg", "bclr", "bset" };
				static constexpr const char* c_Immediates[8] = { "ori", "andi", "subi", "addi", nullptr, "eori", "cmpi", nullptr };
				const uint32_t opcode = m_Opcode;
				const uint32_t mode = (opcode >> 3) & 7;
				const uint32_t reg = opcode & 7;
				const uint32_t size = (opcode >> 6) & 3;
				const uint32_t rx = (opcode >> 9) & 7;

				if (opcode & 0x100)
				{
					if (mode == 1)
					{
						const std::string memory = std::format("{}({})", SignedHex(static_cast<int16_t>(Next())), AddressRegister(reg));
						const char* name = (opcode & 0x40) ? "movep.l" : "movep.w";
						if (opcode & 0x80)
							return Set(name, DataRegister(rx) + "," + memory);
						return Set(name, memory + "," + DataRegister(rx));
					}
					if (!Valid(mode, reg, size == 0 ? c_Data : c_DataAlterable))
						return false;
					return Set(c_Bits[size], DataRegister(rx) + "," + Ea(mode, reg, Byte));
				}

				if (rx == 4)
				{
					if (!Valid(mode, reg, size == 0 ? (c_Data & ~c_Immediate) : c_DataAlterable))
						return false;
					const std::string bit = std::format("#{}", Next() & 0xFF);
					return Set(c_Bits[size], bit + "," + Ea(mode, reg, Byte));
				}

				const char* name = c_Immediates[rx];
				if (name == nullptr)
					return false;
				if ((rx == 0 || rx == 1 || rx == 5) && (opcode & 0xFF) == 0x3C)
					return Set(name, Immediate(Byte) + ",ccr");
				if ((rx == 0 || rx == 1 || rx == 5) && (opcode & 0xFF) == 0x7C)
					return Set(name, Immediate(Word) + ",sr");
				if (size == 3 || !Valid(mode, reg, c_DataAlterable))
					return false;
				const std::string immediate = Immediate(size);
				return Set(std::string(name) + c_SizeSuffix[size], immediate + "," + Ea(mode, reg, size));
			}

			bool DecodeLine4()
			{
				const uint32_t opcode = m_Opcode;
				const uint32_t mode = (opcode >> 3) & 7;
				const uint32_t reg = opcode & 7;
				const uint32_t size = (opcode >> 6) & 3;
				const uint32_t rx = (opcode >> 9) & 7;
				const auto valid = [this, mode, reg](uint32_t allowed) { return Valid(mode, reg, allowed); };

				if (opcode & 0x100)
				{
					if (size == 2 && valid(c_Data))
						return Set("chk.w", Ea(mode, reg, Word) + "," + DataRegister(rx));
					if (size == 3 && valid(c_Control))
						return Set("lea", Ea(mode, reg, Long) + "," + AddressRegister(rx));
					return false;
				}

				switch (rx)
				{
					case 0: case 1: case 2: case 3:
					{
						static constexpr const char* c_Names[4] = { "negx", "clr", "neg", "not" };
						if (size == 3)
						{
							if (rx == 0 && valid(c_DataAlterable))
								return Set("move", "sr," + Ea(mode, reg, Word));
							if (rx == 2 && valid(c_Data))
								return Set("move", Ea(mode, reg, Word) + ",ccr");
							if (rx == 3 && valid(c_Data))
								return Set("move", Ea(mode, reg, Word) + ",sr");
							return false;
						}
						if (!valid(c_DataAlterable))
							return false;
						return Set(std::string(c_Names[rx]) + c_SizeSuffix[size], Ea(mode, reg, size));
					}
					case 4:
						if (size == 0)
							return valid(c_DataAlterable) && Set("nbcd", Ea(mode, reg, Byte));
						if (size == 1)
						{
							if (mode == 0)
								return Set("swap", DataRegister(reg));
							return valid(c_Control) && Set("pea", Ea(mode, reg, Long));
						}
						if (mode == 0)
							return Set(size == 2 ? "ext.w" : "ext.l", DataRegister(reg));
						if (!valid(c_ControlAlterable | c_PreDecrement))
							return false;
						{
							uint32_t list = Next();
							if (mode == 4)
							{
								// Stored reversed for the pre-decrement form: bit 0 is A7.
								uint32_t reversed = 0;
								for (uint32_t bit = 0; bit < 16; bit++)
								{
									if (list & (1u << bit))
										reversed |= 1u << (15 - bit);
								}
								list = reversed;
							}
							return Set(size == 2 ? "movem.w" : "movem.l", RegisterList(list) + "," + Ea(mode, reg, size - 1));
						}
					case 5:
						if (opcode == 0x4AFC)
							return Set("illegal");
						if (!valid(c_DataAlterable))
							return false;
						if (size == 3)
							return Set("tas", Ea(mode, reg, Byte));
						return Set(std::string("tst") + c_SizeSuffix[size], Ea(mode, reg, size));
					case 6:
					{
						if (size < 2 || !valid(c_Control | c_PostIncrement))
							return false;
						const uint32_t list = Next();
						const std::string source = Ea(mode, reg, size - 1);
						return Set(size == 2 ? "movem.w" : "movem.l", source + "," + RegisterList(list));
					}
					default:
						break;
				}

				if (size == 2)
					return valid(c_Control) && Set("jsr", Ea(mode, reg, Long));
				if (size == 3)
					return valid(c_Control) && Set("jmp", Ea(mode, reg, Long));
				if (size == 0)
					return false;
				switch (mode)
				{
					case 0: case 1: return Set("trap", std::format("#{}", opcode & 0xF));
					case 2: return Set("link", AddressRegister(reg) + ",#" + SignedHex(static_cast<int16_t>(Next())));
					case 3: return Set("unlk", AddressRegister(reg));
					case 4: return Set("move", AddressRegister(reg) + ",usp");
					case 5: return Set("move", "usp," + AddressRegister(reg));
					case 6:
						switch (reg)
						{
							case 0: return Set("reset");
							case 1: return Set("nop");
							case 2: return Set("stop", Immediate(Word));
							case 3: return Set("rte");
							case 5: return Set("rts");
							case 6: return Set("trapv");
							case 7: return Set("rtr");
							default: return false;
						}
					default:
						return false;
				}
			}

		private:
			const std::function<uint16_t(uint32_t)>& m_ReadWord;
			uint32_t m_Address;
			uint32_t m_Cursor;
			uint32_t m_Opcode = 0;
			std::string m_Mnemonic;
			std::string m_Operands;
		};
	}

	M68000Instruction DisassembleM68000(const std::function<uint16_t(uint32_t)>& readWord, uint32_t address)
	{
		return Decoder(readWord, address).Run();
	}

}
