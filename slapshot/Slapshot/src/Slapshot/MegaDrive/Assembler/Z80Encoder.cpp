#include "Slapshot/MegaDrive/Assembler/Z80Encoder.h"

#include "Slapshot/MegaDrive/Assembler/AssemblerText.h"

#include <format>
#include <unordered_map>

namespace Slapshot::MegaDrive {

	using namespace AssemblerText;

	enum class Z80Encoder::Family : uint8_t
	{
		Simple, SimpleEd, Load, Arithmetic, Increment, Rotate, Bit, Jump, RelativeJump, Djnz, Call, Return,
		Restart, Stack, Exchange, Input, Output, InterruptMode
	};

	const Z80Encoder::InstructionInfo* Z80Encoder::FindInstruction(std::string_view mnemonic)
	{
		static const std::unordered_map<std::string_view, InstructionInfo> s_Instructions =
		{
			{ "nop", { Family::Simple, 0x00 } }, { "halt", { Family::Simple, 0x76 } }, { "di", { Family::Simple, 0xF3 } },
			{ "ei", { Family::Simple, 0xFB } }, { "rlca", { Family::Simple, 0x07 } }, { "rrca", { Family::Simple, 0x0F } },
			{ "rla", { Family::Simple, 0x17 } }, { "rra", { Family::Simple, 0x1F } }, { "daa", { Family::Simple, 0x27 } },
			{ "cpl", { Family::Simple, 0x2F } }, { "scf", { Family::Simple, 0x37 } }, { "ccf", { Family::Simple, 0x3F } },
			{ "exx", { Family::Simple, 0xD9 } },
			{ "neg", { Family::SimpleEd, 0x44 } }, { "retn", { Family::SimpleEd, 0x45 } }, { "reti", { Family::SimpleEd, 0x4D } },
			{ "rrd", { Family::SimpleEd, 0x67 } }, { "rld", { Family::SimpleEd, 0x6F } },
			{ "ldi", { Family::SimpleEd, 0xA0 } }, { "cpi", { Family::SimpleEd, 0xA1 } }, { "ini", { Family::SimpleEd, 0xA2 } },
			{ "outi", { Family::SimpleEd, 0xA3 } }, { "ldd", { Family::SimpleEd, 0xA8 } }, { "cpd", { Family::SimpleEd, 0xA9 } },
			{ "ind", { Family::SimpleEd, 0xAA } }, { "outd", { Family::SimpleEd, 0xAB } }, { "ldir", { Family::SimpleEd, 0xB0 } },
			{ "cpir", { Family::SimpleEd, 0xB1 } }, { "inir", { Family::SimpleEd, 0xB2 } }, { "otir", { Family::SimpleEd, 0xB3 } },
			{ "lddr", { Family::SimpleEd, 0xB8 } }, { "cpdr", { Family::SimpleEd, 0xB9 } }, { "indr", { Family::SimpleEd, 0xBA } },
			{ "otdr", { Family::SimpleEd, 0xBB } },
			{ "ld", { Family::Load, 0 } },
			{ "add", { Family::Arithmetic, 0 } }, { "adc", { Family::Arithmetic, 1 } }, { "sub", { Family::Arithmetic, 2 } },
			{ "sbc", { Family::Arithmetic, 3 } }, { "and", { Family::Arithmetic, 4 } }, { "xor", { Family::Arithmetic, 5 } },
			{ "or", { Family::Arithmetic, 6 } }, { "cp", { Family::Arithmetic, 7 } },
			{ "inc", { Family::Increment, 0 } }, { "dec", { Family::Increment, 1 } },
			{ "rlc", { Family::Rotate, 0 } }, { "rrc", { Family::Rotate, 1 } }, { "rl", { Family::Rotate, 2 } },
			{ "rr", { Family::Rotate, 3 } }, { "sla", { Family::Rotate, 4 } }, { "sra", { Family::Rotate, 5 } },
			{ "sll", { Family::Rotate, 6 } }, { "sl1", { Family::Rotate, 6 } }, { "sli", { Family::Rotate, 6 } },
			{ "srl", { Family::Rotate, 7 } },
			{ "bit", { Family::Bit, 0x40 } }, { "res", { Family::Bit, 0x80 } }, { "set", { Family::Bit, 0xC0 } },
			{ "jp", { Family::Jump, 0 } }, { "jr", { Family::RelativeJump, 0 } }, { "djnz", { Family::Djnz, 0 } },
			{ "call", { Family::Call, 0 } }, { "ret", { Family::Return, 0 } }, { "rst", { Family::Restart, 0 } },
			{ "push", { Family::Stack, 0xC5 } }, { "pop", { Family::Stack, 0xC1 } }, { "ex", { Family::Exchange, 0 } },
			{ "in", { Family::Input, 0 } }, { "out", { Family::Output, 0 } }, { "im", { Family::InterruptMode, 0 } },
		};
		auto iterator = s_Instructions.find(mnemonic);
		return iterator == s_Instructions.end() ? nullptr : &iterator->second;
	}

	Z80Encoder::Z80Encoder(const AssemblerOptions& options)
		: AssemblerCore(options, AssemblerCpuTraits{ false, false, true, true, 1 })
	{
	}

	bool Z80Encoder::IsInstruction(std::string_view mnemonic) const
	{
		return FindInstruction(mnemonic) != nullptr;
	}

	// ---------------------------------------------------------------------------------------------------
	// Operands
	// ---------------------------------------------------------------------------------------------------

	int Z80Encoder::ParseCondition(std::string_view text)
	{
		static constexpr const char* c_Names[] = { "nz", "z", "nc", "c", "po", "pe", "p", "m" };
		for (int index = 0; index < 8; index++)
		{
			if (EqualsIgnoreCase(text, c_Names[index]))
				return index;
		}
		return -1;
	}

	bool Z80Encoder::ParseOperand(std::string_view text, Operand& operand)
	{
		struct RegisterName
		{
			const char* Name;
			OperandKind Kind;
			uint8_t Code;
			uint8_t Prefix;
		};
		static constexpr RegisterName c_Registers[] =
		{
			{ "a", OperandKind::Register8, 7, 0 }, { "b", OperandKind::Register8, 0, 0 }, { "c", OperandKind::Register8, 1, 0 },
			{ "d", OperandKind::Register8, 2, 0 }, { "e", OperandKind::Register8, 3, 0 }, { "h", OperandKind::Register8, 4, 0 },
			{ "l", OperandKind::Register8, 5, 0 },
			{ "ixh", OperandKind::Register8, 4, 0xDD }, { "ixl", OperandKind::Register8, 5, 0xDD },
			{ "iyh", OperandKind::Register8, 4, 0xFD }, { "iyl", OperandKind::Register8, 5, 0xFD },
			{ "bc", OperandKind::Register16, 0, 0 }, { "de", OperandKind::Register16, 1, 0 }, { "hl", OperandKind::Register16, 2, 0 },
			{ "sp", OperandKind::Register16, 3, 0 }, { "af", OperandKind::Register16, 4, 0 },
			{ "ix", OperandKind::Register16, 2, 0xDD }, { "iy", OperandKind::Register16, 2, 0xFD },
			{ "af'", OperandKind::AfShadow, 0, 0 }, { "i", OperandKind::InterruptVector, 0, 0 }, { "r", OperandKind::Refresh, 0, 0 },
			{ "f", OperandKind::Flags, 6, 0 },
		};

		operand = {};
		text = Trim(text);
		operand.Text = text;
		if (text.empty())
			return Fail(std::format("{}: an operand is missing", m_Mnemonic));

		if (text.size() <= 3)
		{
			for (const RegisterName& name : c_Registers)
			{
				if (EqualsIgnoreCase(text, name.Name))
				{
					operand.Kind = name.Kind;
					operand.Code = name.Code;
					operand.Prefix = name.Prefix;
					return true;
				}
			}
		}

		if (!IsWrappedInParentheses(text))
		{
			operand.Kind = OperandKind::Immediate;
			return EvaluateExpression(text, operand.Value);
		}

		std::string_view inner = Trim(text.substr(1, text.size() - 2));
		if (EqualsIgnoreCase(inner, "hl"))
		{
			operand.Kind = OperandKind::IndirectHl;
			operand.Code = 6;
			return true;
		}
		if (EqualsIgnoreCase(inner, "bc") || EqualsIgnoreCase(inner, "de") || EqualsIgnoreCase(inner, "sp"))
		{
			operand.Kind = OperandKind::IndirectRegister16;
			operand.Code = ToLower(inner[0]) == 'b' ? 0 : ToLower(inner[0]) == 'd' ? 1 : 3;
			return true;
		}
		if (EqualsIgnoreCase(inner, "c"))
		{
			operand.Kind = OperandKind::IndirectC;
			return true;
		}
		if (inner.size() >= 2 && ToLower(inner[0]) == 'i' && (ToLower(inner[1]) == 'x' || ToLower(inner[1]) == 'y')
			&& (inner.size() == 2 || !IsIdentifierChar(inner[2])))
		{
			operand.Kind = OperandKind::IndirectIndex;
			operand.Code = 6;
			operand.Prefix = ToLower(inner[1]) == 'x' ? 0xDD : 0xFD;
			std::string_view displacement = Trim(inner.substr(2));
			if (displacement.empty())
				return true;
			if (displacement[0] != '+' && displacement[0] != '-')
				return Fail(std::format("{}: '+' or '-' expected after the index register in '{}'", m_Mnemonic, text));
			operand.HasDisplacement = true;
			return EvaluateExpression(displacement, operand.Value);
		}

		operand.Kind = OperandKind::IndirectAddress;
		return EvaluateExpression(inner, operand.Value);
	}

	bool Z80Encoder::IsByteOperand(const Operand& operand)
	{
		return operand.Kind == OperandKind::Register8 || operand.Kind == OperandKind::IndirectHl || operand.Kind == OperandKind::IndirectIndex;
	}

	bool Z80Encoder::IsRegisterA(const Operand& operand)
	{
		return operand.Kind == OperandKind::Register8 && operand.Code == 7;
	}

	// ---------------------------------------------------------------------------------------------------
	// Emission helpers
	// ---------------------------------------------------------------------------------------------------

	void Z80Encoder::Byte(uint8_t value)
	{
		m_Bytes.push_back(value);
	}

	void Z80Encoder::Byte8(const ExpressionValue& value)
	{
		if (value.Value < -0x80 || value.Value > 0xFF)
			ValueError(value, std::format("{}: value {} does not fit in 8 bits", m_Mnemonic, value.Value));
		Byte(static_cast<uint8_t>(value.Value));
	}

	void Z80Encoder::Word16(const ExpressionValue& value)
	{
		if (value.Value < -0x8000 || value.Value > 0xFFFF)
			ValueError(value, std::format("{}: value {} does not fit in 16 bits", m_Mnemonic, value.Value));
		Byte(static_cast<uint8_t>(value.Value));
		Byte(static_cast<uint8_t>(value.Value >> 8));
	}

	void Z80Encoder::Displacement(const Operand& operand)
	{
		if (operand.Kind != OperandKind::IndirectIndex)
			return;
		if (operand.Value.Value < -0x80 || operand.Value.Value > 0x7F)
			ValueError(operand.Value, std::format("{}: index displacement {} is not in the range -128 to 127", m_Mnemonic, operand.Value.Value));
		Byte(static_cast<uint8_t>(operand.Value.Value));
	}

	void Z80Encoder::Relative(const ExpressionValue& target)
	{
		// JR and DJNZ are two bytes long; the displacement counts from the following instruction.
		int64_t displacement = target.Value - (ProgramCounter() + 2);
		if (displacement < -0x80 || displacement > 0x7F)
			ValueError(target, std::format("{}: relative jump out of range ({} bytes; the limit is -128 to 127)", m_Mnemonic, displacement));
		Byte(static_cast<uint8_t>(displacement));
	}

	void Z80Encoder::ByteOperandOpcode(const Operand& operand, uint8_t opcode)
	{
		if (operand.Prefix != 0)
			Byte(operand.Prefix);
		Byte(opcode);
		Displacement(operand);
	}

	bool Z80Encoder::Fail(std::string message)
	{
		Error(std::move(message));
		return false;
	}

	bool Z80Encoder::RequireOperands(uint32_t minimum, uint32_t maximum)
	{
		if (m_OperandCount >= minimum && m_OperandCount <= maximum)
			return true;
		if (minimum == maximum)
			return Fail(std::format("{} needs {} operand{}, {} given", m_Mnemonic, minimum, minimum == 1 ? "" : "s", m_OperandCount));
		return Fail(std::format("{} needs {} to {} operands, {} given", m_Mnemonic, minimum, maximum, m_OperandCount));
	}

	// ---------------------------------------------------------------------------------------------------
	// Dispatch
	// ---------------------------------------------------------------------------------------------------

	void Z80Encoder::AssembleInstruction(std::string_view mnemonic, char size, std::string_view operandField)
	{
		const InstructionInfo* info = FindInstruction(mnemonic);
		if (info == nullptr)
			return;
		m_Mnemonic = mnemonic;
		m_Bytes.clear();
		if (size != 0)
		{
			Error(std::format("{}: Z80 instructions take no size suffix", mnemonic));
			return;
		}

		SplitOperands(operandField, true, m_OperandTexts);
		if (m_OperandTexts.size() > 3)
		{
			Error(std::format("{}: too many operands", mnemonic));
			return;
		}
		m_OperandCount = static_cast<uint32_t>(m_OperandTexts.size());

		// Conditions (nz, c, pe...) look like registers or symbols, so the instructions that take one parse
		// their operands themselves.
		bool parseOperands = info->Group != Family::Jump && info->Group != Family::RelativeJump && info->Group != Family::Call
			&& info->Group != Family::Return;
		for (uint32_t index = 0; parseOperands && index < m_OperandCount; index++)
		{
			if (!ParseOperand(m_OperandTexts[index], m_Operand[index]))
				return;
		}

		bool valid = false;
		switch (info->Group)
		{
			case Family::Simple:
				valid = RequireOperands(0, 0);
				Byte(info->Base);
				break;
			case Family::SimpleEd:
				valid = RequireOperands(0, 0);
				Byte(0xED);
				Byte(info->Base);
				break;
			case Family::Load: valid = EncodeLoad(); break;
			case Family::Arithmetic: valid = EncodeArithmetic(info->Base); break;
			case Family::Increment: valid = EncodeIncrement(info->Base); break;
			case Family::Rotate: valid = EncodeRotate(info->Base); break;
			case Family::Bit: valid = EncodeBit(info->Base); break;
			case Family::Jump: valid = EncodeJump(); break;
			case Family::RelativeJump: valid = EncodeRelativeJump(false); break;
			case Family::Djnz: valid = EncodeRelativeJump(true); break;
			case Family::Call: valid = EncodeCall(); break;
			case Family::Return: valid = EncodeReturn(); break;
			case Family::Restart: valid = EncodeRestart(); break;
			case Family::Stack: valid = EncodeStack(info->Base); break;
			case Family::Exchange: valid = EncodeExchange(); break;
			case Family::Input: valid = EncodeInput(); break;
			case Family::Output: valid = EncodeOutput(); break;
			case Family::InterruptMode: valid = EncodeInterruptMode(); break;
		}
		if (!valid)
			return;
		for (uint8_t byte : m_Bytes)
			EmitByte(byte);
	}

	// ---------------------------------------------------------------------------------------------------
	// Instruction families
	// ---------------------------------------------------------------------------------------------------

	bool Z80Encoder::EncodeLoad()
	{
		if (!RequireOperands(2, 2))
			return false;
		const Operand& destination = m_Operand[0];
		const Operand& source = m_Operand[1];
		auto invalid = [&]() { return Fail(std::format("ld {},{} is not a valid combination", destination.Text, source.Text)); };

		if (IsByteOperand(destination) && IsByteOperand(source))
		{
			bool destinationMemory = destination.Kind != OperandKind::Register8;
			bool sourceMemory = source.Kind != OperandKind::Register8;
			if (destinationMemory && sourceMemory)
				return invalid();
			// An index prefix changes the meaning of H and L in the whole instruction, so IXH/IXL cannot be
			// combined with H, L, (HL), a memory operand or a register of the other index pair.
			const Operand& other = destinationMemory ? source : destination;
			if ((destinationMemory || sourceMemory) && other.Prefix != 0)
				return invalid();
			if (!destinationMemory && !sourceMemory)
			{
				if (destination.Prefix != 0 && source.Prefix != 0 && destination.Prefix != source.Prefix)
					return invalid();
				bool anyPrefix = destination.Prefix != 0 || source.Prefix != 0;
				bool plainHl = (destination.Prefix == 0 && (destination.Code == 4 || destination.Code == 5))
					|| (source.Prefix == 0 && (source.Code == 4 || source.Code == 5));
				if (anyPrefix && plainHl)
					return invalid();
			}
			uint8_t prefix = destination.Prefix != 0 ? destination.Prefix : source.Prefix;
			if (prefix != 0)
				Byte(prefix);
			Byte(static_cast<uint8_t>(0x40 | (destination.Code << 3) | source.Code));
			Displacement(destination);
			Displacement(source);
			return true;
		}
		if (IsByteOperand(destination) && source.Kind == OperandKind::Immediate)
		{
			ByteOperandOpcode(destination, static_cast<uint8_t>(0x06 | (destination.Code << 3)));
			Byte8(source.Value);
			return true;
		}

		if (IsRegisterA(destination) && destination.Prefix == 0)
		{
			switch (source.Kind)
			{
				case OperandKind::IndirectRegister16:
					if (source.Code == 3)
						return invalid();
					Byte(source.Code == 0 ? 0x0A : 0x1A);
					return true;
				case OperandKind::IndirectAddress:
					Byte(0x3A);
					Word16(source.Value);
					return true;
				case OperandKind::InterruptVector:
					Byte(0xED);
					Byte(0x57);
					return true;
				case OperandKind::Refresh:
					Byte(0xED);
					Byte(0x5F);
					return true;
				default:
					return invalid();
			}
		}
		if (IsRegisterA(source) && source.Prefix == 0)
		{
			switch (destination.Kind)
			{
				case OperandKind::IndirectRegister16:
					if (destination.Code == 3)
						return invalid();
					Byte(destination.Code == 0 ? 0x02 : 0x12);
					return true;
				case OperandKind::IndirectAddress:
					Byte(0x32);
					Word16(destination.Value);
					return true;
				case OperandKind::InterruptVector:
					Byte(0xED);
					Byte(0x47);
					return true;
				case OperandKind::Refresh:
					Byte(0xED);
					Byte(0x4F);
					return true;
				default:
					return invalid();
			}
		}

		if (destination.Kind == OperandKind::Register16 && destination.Code != 4)
		{
			if (source.Kind == OperandKind::Immediate)
			{
				if (destination.Prefix != 0)
					Byte(destination.Prefix);
				Byte(static_cast<uint8_t>(0x01 | (destination.Code << 4)));
				Word16(source.Value);
				return true;
			}
			if (source.Kind == OperandKind::IndirectAddress)
			{
				if (destination.Code == 2)
				{
					if (destination.Prefix != 0)
						Byte(destination.Prefix);
					Byte(0x2A);
				}
				else
				{
					Byte(0xED);
					Byte(static_cast<uint8_t>(0x4B | (destination.Code << 4)));
				}
				Word16(source.Value);
				return true;
			}
			if (destination.Code == 3 && source.Kind == OperandKind::Register16 && source.Code == 2)
			{
				if (source.Prefix != 0)
					Byte(source.Prefix);
				Byte(0xF9);
				return true;
			}
			return invalid();
		}
		if (destination.Kind == OperandKind::IndirectAddress && source.Kind == OperandKind::Register16 && source.Code != 4)
		{
			if (source.Code == 2)
			{
				if (source.Prefix != 0)
					Byte(source.Prefix);
				Byte(0x22);
			}
			else
			{
				Byte(0xED);
				Byte(static_cast<uint8_t>(0x43 | (source.Code << 4)));
			}
			Word16(destination.Value);
			return true;
		}
		return invalid();
	}

	bool Z80Encoder::EncodeArithmetic(uint8_t operation)
	{
		if (!RequireOperands(1, 2))
			return false;

		// 16-bit forms: add hl/ix/iy,rr; adc hl,rr; sbc hl,rr
		if (m_OperandCount == 2 && m_Operand[0].Kind == OperandKind::Register16)
		{
			const Operand& destination = m_Operand[0];
			const Operand& source = m_Operand[1];
			bool sourceValid = source.Kind == OperandKind::Register16 && source.Code != 4
				&& (source.Code == 2 ? source.Prefix == destination.Prefix : source.Prefix == 0);
			if (destination.Code != 2 || !sourceValid || (operation != 0 && operation != 1 && operation != 3)
				|| (operation != 0 && destination.Prefix != 0))
				return Fail(std::format("{} {},{} is not a valid combination", m_Mnemonic, destination.Text, source.Text));
			if (operation == 0)
			{
				if (destination.Prefix != 0)
					Byte(destination.Prefix);
				Byte(static_cast<uint8_t>(0x09 | (source.Code << 4)));
			}
			else
			{
				Byte(0xED);
				Byte(static_cast<uint8_t>((operation == 1 ? 0x4A : 0x42) | (source.Code << 4)));
			}
			return true;
		}

		if (m_OperandCount == 2 && !(IsRegisterA(m_Operand[0]) && m_Operand[0].Prefix == 0))
			return Fail(std::format("{}: the first operand must be A", m_Mnemonic));
		const Operand& source = m_Operand[m_OperandCount - 1];
		if (IsByteOperand(source))
		{
			ByteOperandOpcode(source, static_cast<uint8_t>(0x80 | (operation << 3) | source.Code));
			return true;
		}
		if (source.Kind == OperandKind::Immediate)
		{
			Byte(static_cast<uint8_t>(0xC6 | (operation << 3)));
			Byte8(source.Value);
			return true;
		}
		return Fail(std::format("{}: '{}' is not a valid operand", m_Mnemonic, source.Text));
	}

	bool Z80Encoder::EncodeIncrement(uint8_t isDecrement)
	{
		if (!RequireOperands(1, 1))
			return false;
		const Operand& operand = m_Operand[0];
		if (IsByteOperand(operand))
		{
			ByteOperandOpcode(operand, static_cast<uint8_t>(0x04 | (operand.Code << 3) | isDecrement));
			return true;
		}
		if (operand.Kind == OperandKind::Register16 && operand.Code != 4)
		{
			if (operand.Prefix != 0)
				Byte(operand.Prefix);
			Byte(static_cast<uint8_t>((isDecrement != 0 ? 0x0B : 0x03) | (operand.Code << 4)));
			return true;
		}
		return Fail(std::format("{}: '{}' is not a valid operand", m_Mnemonic, operand.Text));
	}

	bool Z80Encoder::EncodeRotate(uint8_t operation)
	{
		if (!RequireOperands(1, 2))
			return false;
		const Operand& operand = m_Operand[0];
		uint8_t code = operand.Code;
		if (m_OperandCount == 2)
		{
			// Undocumented: the result of the indexed operation is also stored in a register.
			const Operand& copy = m_Operand[1];
			if (operand.Kind != OperandKind::IndirectIndex || copy.Kind != OperandKind::Register8 || copy.Prefix != 0)
				return Fail(std::format("{}: the two-operand form is (ix+d),r or (iy+d),r", m_Mnemonic));
			code = copy.Code;
		}
		if (!IsByteOperand(operand) || (operand.Kind == OperandKind::Register8 && operand.Prefix != 0))
			return Fail(std::format("{}: '{}' is not a valid operand", m_Mnemonic, operand.Text));

		if (operand.Prefix != 0)
			Byte(operand.Prefix);
		Byte(0xCB);
		Displacement(operand);
		Byte(static_cast<uint8_t>((operation << 3) | code));
		return true;
	}

	bool Z80Encoder::EncodeBit(uint8_t base)
	{
		if (!RequireOperands(2, 3))
			return false;
		const Operand& bit = m_Operand[0];
		const Operand& operand = m_Operand[1];
		uint8_t code = operand.Code;
		if (bit.Kind != OperandKind::Immediate)
			return Fail(std::format("{}: the bit number must be a value from 0 to 7", m_Mnemonic));
		if (m_OperandCount == 3)
		{
			const Operand& copy = m_Operand[2];
			if (base == 0x40 || operand.Kind != OperandKind::IndirectIndex || copy.Kind != OperandKind::Register8 || copy.Prefix != 0)
				return Fail(std::format("{}: the three-operand form is n,(ix+d),r or n,(iy+d),r for RES and SET", m_Mnemonic));
			code = copy.Code;
		}
		if (!IsByteOperand(operand) || (operand.Kind == OperandKind::Register8 && operand.Prefix != 0))
			return Fail(std::format("{}: '{}' is not a valid operand", m_Mnemonic, operand.Text));
		if (bit.Value.Value < 0 || bit.Value.Value > 7)
			ValueError(bit.Value, std::format("{}: bit number {} is not in the range 0-7", m_Mnemonic, bit.Value.Value));

		if (operand.Prefix != 0)
			Byte(operand.Prefix);
		Byte(0xCB);
		Displacement(operand);
		Byte(static_cast<uint8_t>(base | ((bit.Value.Value & 7) << 3) | code));
		return true;
	}

	bool Z80Encoder::EncodeJump()
	{
		if (!RequireOperands(1, 2))
			return false;
		if (m_OperandCount == 2)
		{
			int condition = ParseCondition(m_OperandTexts[0]);
			if (condition < 0)
				return Fail(std::format("jp: '{}' is not a condition", m_OperandTexts[0]));
			if (!ParseOperand(m_OperandTexts[1], m_Operand[1]))
				return false;
			if (m_Operand[1].Kind != OperandKind::Immediate)
				return Fail(std::format("jp: '{}' is not an address", m_OperandTexts[1]));
			Byte(static_cast<uint8_t>(0xC2 | (condition << 3)));
			Word16(m_Operand[1].Value);
			return true;
		}

		if (!ParseOperand(m_OperandTexts[0], m_Operand[0]))
			return false;
		const Operand& target = m_Operand[0];
		bool viaRegister = target.Kind == OperandKind::IndirectHl || (target.Kind == OperandKind::IndirectIndex && !target.HasDisplacement)
			|| (target.Kind == OperandKind::Register16 && target.Code == 2);
		if (viaRegister)
		{
			if (target.Prefix != 0)
				Byte(target.Prefix);
			Byte(0xE9);
			return true;
		}
		if (target.Kind != OperandKind::Immediate)
			return Fail(std::format("jp: '{}' is not an address", target.Text));
		Byte(0xC3);
		Word16(target.Value);
		return true;
	}

	bool Z80Encoder::EncodeRelativeJump(bool isDjnz)
	{
		if (!RequireOperands(1, isDjnz ? 1 : 2))
			return false;
		uint8_t opcode = isDjnz ? 0x10 : 0x18;
		if (m_OperandCount == 2)
		{
			int condition = ParseCondition(m_OperandTexts[0]);
			if (condition < 0 || condition > 3)
				return Fail(std::format("jr: '{}' is not one of the conditions nz, z, nc, c", m_OperandTexts[0]));
			opcode = static_cast<uint8_t>(0x20 | (condition << 3));
		}
		Operand& target = m_Operand[0];
		if (!ParseOperand(m_OperandTexts[m_OperandCount - 1], target))
			return false;
		if (target.Kind != OperandKind::Immediate)
			return Fail(std::format("{}: '{}' is not an address", m_Mnemonic, target.Text));
		Byte(opcode);
		Relative(target.Value);
		return true;
	}

	bool Z80Encoder::EncodeCall()
	{
		if (!RequireOperands(1, 2))
			return false;
		uint8_t opcode = 0xCD;
		if (m_OperandCount == 2)
		{
			int condition = ParseCondition(m_OperandTexts[0]);
			if (condition < 0)
				return Fail(std::format("call: '{}' is not a condition", m_OperandTexts[0]));
			opcode = static_cast<uint8_t>(0xC4 | (condition << 3));
		}
		Operand& target = m_Operand[0];
		if (!ParseOperand(m_OperandTexts[m_OperandCount - 1], target))
			return false;
		if (target.Kind != OperandKind::Immediate)
			return Fail(std::format("call: '{}' is not an address", target.Text));
		Byte(opcode);
		Word16(target.Value);
		return true;
	}

	bool Z80Encoder::EncodeReturn()
	{
		if (!RequireOperands(0, 1))
			return false;
		if (m_OperandCount == 0)
		{
			Byte(0xC9);
			return true;
		}
		int condition = ParseCondition(m_OperandTexts[0]);
		if (condition < 0)
			return Fail(std::format("ret: '{}' is not a condition", m_OperandTexts[0]));
		Byte(static_cast<uint8_t>(0xC0 | (condition << 3)));
		return true;
	}

	bool Z80Encoder::EncodeRestart()
	{
		if (!RequireOperands(1, 1))
			return false;
		const Operand& vector = m_Operand[0];
		if (vector.Kind != OperandKind::Immediate)
			return Fail("rst needs one of the addresses 0, 8, 16, 24, 32, 40, 48, 56");
		int64_t value = vector.Value.Value;
		if (value < 0 || value > 0x38 || (value & 7) != 0)
			ValueError(vector.Value, std::format("rst: {} is not one of the addresses 0, 8, 16, 24, 32, 40, 48, 56", value));
		Byte(static_cast<uint8_t>(0xC7 | (value & 0x38)));
		return true;
	}

	bool Z80Encoder::EncodeStack(uint8_t base)
	{
		if (!RequireOperands(1, 1))
			return false;
		const Operand& operand = m_Operand[0];
		// SP is not a PUSH/POP operand; AF takes its slot in the encoding.
		if (operand.Kind != OperandKind::Register16 || operand.Code == 3)
			return Fail(std::format("{}: '{}' is not one of bc, de, hl, af, ix, iy", m_Mnemonic, operand.Text));
		if (operand.Prefix != 0)
			Byte(operand.Prefix);
		uint8_t code = operand.Code == 4 ? 3 : operand.Code;
		Byte(static_cast<uint8_t>(base | (code << 4)));
		return true;
	}

	bool Z80Encoder::EncodeExchange()
	{
		if (!RequireOperands(2, 2))
			return false;
		const Operand& first = m_Operand[0];
		const Operand& second = m_Operand[1];
		auto isPlain = [](const Operand& operand, uint8_t code) { return operand.Kind == OperandKind::Register16 && operand.Code == code && operand.Prefix == 0; };

		if ((isPlain(first, 1) && isPlain(second, 2)) || (isPlain(first, 2) && isPlain(second, 1)))
		{
			Byte(0xEB);
			return true;
		}
		if (isPlain(first, 4) && (second.Kind == OperandKind::AfShadow || isPlain(second, 4)))
		{
			Byte(0x08);
			return true;
		}
		if (first.Kind == OperandKind::IndirectRegister16 && first.Code == 3 && second.Kind == OperandKind::Register16 && second.Code == 2)
		{
			if (second.Prefix != 0)
				Byte(second.Prefix);
			Byte(0xE3);
			return true;
		}
		return Fail(std::format("ex {},{} is not a valid combination", first.Text, second.Text));
	}

	bool Z80Encoder::EncodeInput()
	{
		if (!RequireOperands(1, 2))
			return false;
		if (m_OperandCount == 1)
		{
			// Undocumented: IN (C) reads the port and only sets the flags.
			if (m_Operand[0].Kind != OperandKind::IndirectC)
				return Fail("in with one operand must be in (c)");
			Byte(0xED);
			Byte(0x70);
			return true;
		}
		const Operand& destination = m_Operand[0];
		const Operand& port = m_Operand[1];
		if (port.Kind == OperandKind::IndirectC)
		{
			bool flagsOnly = destination.Kind == OperandKind::Flags;
			if (!flagsOnly && (destination.Kind != OperandKind::Register8 || destination.Prefix != 0))
				return Fail(std::format("in: '{}' is not an 8-bit register", destination.Text));
			Byte(0xED);
			Byte(static_cast<uint8_t>(0x40 | ((flagsOnly ? 6 : destination.Code) << 3)));
			return true;
		}
		if (port.Kind == OperandKind::IndirectAddress && IsRegisterA(destination) && destination.Prefix == 0)
		{
			Byte(0xDB);
			Byte8(port.Value);
			return true;
		}
		return Fail(std::format("in {},{} is not a valid combination", destination.Text, port.Text));
	}

	bool Z80Encoder::EncodeOutput()
	{
		if (!RequireOperands(2, 2))
			return false;
		const Operand& port = m_Operand[0];
		const Operand& source = m_Operand[1];
		if (port.Kind == OperandKind::IndirectC)
		{
			// Undocumented: OUT (C),0
			bool zero = source.Kind == OperandKind::Immediate && source.Value.Known && source.Value.Value == 0;
			if (!zero && (source.Kind != OperandKind::Register8 || source.Prefix != 0))
				return Fail(std::format("out: '{}' is not an 8-bit register", source.Text));
			Byte(0xED);
			Byte(static_cast<uint8_t>(0x41 | ((zero ? 6 : source.Code) << 3)));
			return true;
		}
		if (port.Kind == OperandKind::IndirectAddress && IsRegisterA(source) && source.Prefix == 0)
		{
			Byte(0xD3);
			Byte8(port.Value);
			return true;
		}
		return Fail(std::format("out {},{} is not a valid combination", port.Text, source.Text));
	}

	bool Z80Encoder::EncodeInterruptMode()
	{
		if (!RequireOperands(1, 1))
			return false;
		const Operand& mode = m_Operand[0];
		if (mode.Kind != OperandKind::Immediate)
			return Fail("im needs 0, 1 or 2");
		static constexpr uint8_t c_Opcodes[] = { 0x46, 0x56, 0x5E };
		int64_t value = mode.Value.Value;
		if (value < 0 || value > 2)
		{
			ValueError(mode.Value, std::format("im: mode {} is not 0, 1 or 2", value));
			value = 0;
		}
		Byte(0xED);
		Byte(c_Opcodes[value]);
		return true;
	}

}
