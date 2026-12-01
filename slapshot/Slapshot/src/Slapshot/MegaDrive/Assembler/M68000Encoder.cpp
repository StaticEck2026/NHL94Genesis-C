#include "Slapshot/MegaDrive/Assembler/M68000Encoder.h"

#include "Slapshot/MegaDrive/Assembler/AssemblerText.h"

#include <format>
#include <unordered_map>

namespace Slapshot::MegaDrive {

	using namespace AssemblerText;

	enum class M68000Encoder::Family : uint8_t
	{
		Move, MoveA, MoveQ, MoveM, MoveP, AddSub, AddSubA, AddSubI, AddSubQ, AddSubX, Bcd, AndOr, Eor,
		LogicalImmediate, Cmp, CmpA, CmpI, CmpM, Unary, ByteOperand, Shift, Bit, Branch, Dbcc, Control,
		Lea, Chk, MulDiv, Exg, Ext, Swap, Unlk, Link, Simple, Stop, Trap
	};

	namespace {

		// One bit per addressing mode, for the tables of modes an instruction accepts.
		constexpr uint32_t c_ModeDataRegister = 0x001;
		constexpr uint32_t c_ModeAddressRegister = 0x002;
		constexpr uint32_t c_ModeIndirect = 0x004;
		constexpr uint32_t c_ModePostIncrement = 0x008;
		constexpr uint32_t c_ModePreDecrement = 0x010;
		constexpr uint32_t c_ModeDisplacement = 0x020;
		constexpr uint32_t c_ModeIndex = 0x040;
		constexpr uint32_t c_ModeAbsoluteShort = 0x080;
		constexpr uint32_t c_ModeAbsoluteLong = 0x100;
		constexpr uint32_t c_ModePcDisplacement = 0x200;
		constexpr uint32_t c_ModePcIndex = 0x400;
		constexpr uint32_t c_ModeImmediate = 0x800;

		constexpr uint32_t c_ModesAll = 0xFFF;
		constexpr uint32_t c_ModesData = c_ModesAll & ~c_ModeAddressRegister;
		constexpr uint32_t c_ModesControl = c_ModeIndirect | c_ModeDisplacement | c_ModeIndex | c_ModeAbsoluteShort | c_ModeAbsoluteLong
			| c_ModePcDisplacement | c_ModePcIndex;
		constexpr uint32_t c_ModesAlterable = c_ModeDataRegister | c_ModeAddressRegister | c_ModeIndirect | c_ModePostIncrement | c_ModePreDecrement
			| c_ModeDisplacement | c_ModeIndex | c_ModeAbsoluteShort | c_ModeAbsoluteLong;
		constexpr uint32_t c_ModesDataAlterable = c_ModesAlterable & ~c_ModeAddressRegister;
		constexpr uint32_t c_ModesMemoryAlterable = c_ModesDataAlterable & ~c_ModeDataRegister;
		constexpr uint32_t c_ModesControlAlterable = c_ModeIndirect | c_ModeDisplacement | c_ModeIndex | c_ModeAbsoluteShort | c_ModeAbsoluteLong;

		constexpr uint16_t SizeBits(char size)
		{
			return size == 'b' ? 0 : size == 'w' ? 1 : 2;
		}

		constexpr uint32_t SizeBytes(char size)
		{
			return size == 'b' ? 1 : size == 'w' ? 2 : 4;
		}

		bool FitsShortAddress(int64_t value)
		{
			return (value >= -0x8000ll && value <= 0x7FFFll) || (value >= 0xFFFF8000ll && value <= 0xFFFFFFFFll);
		}

		struct ConditionName
		{
			const char* Name;
			uint16_t Code;
		};

		constexpr ConditionName c_Conditions[] =
		{
			{ "t", 0 }, { "f", 1 }, { "hi", 2 }, { "ls", 3 }, { "cc", 4 }, { "hs", 4 }, { "cs", 5 }, { "lo", 5 },
			{ "ne", 6 }, { "eq", 7 }, { "vc", 8 }, { "vs", 9 }, { "pl", 10 }, { "mi", 11 }, { "ge", 12 }, { "lt", 13 },
			{ "gt", 14 }, { "le", 15 },
		};

	}

	const M68000Encoder::InstructionInfo* M68000Encoder::FindInstruction(std::string_view mnemonic)
	{
		static const std::unordered_map<std::string, InstructionInfo> s_Instructions = []
		{
			std::unordered_map<std::string, InstructionInfo> table =
			{
				{ "move", { Family::Move, 0 } }, { "movea", { Family::MoveA, 0 } }, { "moveq", { Family::MoveQ, 0 } },
				{ "movem", { Family::MoveM, 0 } }, { "movep", { Family::MoveP, 0 } },
				{ "add", { Family::AddSub, 0xD000 } }, { "sub", { Family::AddSub, 0x9000 } },
				{ "adda", { Family::AddSubA, 0xD000 } }, { "suba", { Family::AddSubA, 0x9000 } },
				{ "addi", { Family::AddSubI, 0x0600 } }, { "subi", { Family::AddSubI, 0x0400 } },
				{ "addq", { Family::AddSubQ, 0x5000 } }, { "subq", { Family::AddSubQ, 0x5100 } },
				{ "addx", { Family::AddSubX, 0xD100 } }, { "subx", { Family::AddSubX, 0x9100 } },
				{ "abcd", { Family::Bcd, 0xC100 } }, { "sbcd", { Family::Bcd, 0x8100 } },
				{ "and", { Family::AndOr, 0xC000 } }, { "or", { Family::AndOr, 0x8000 } }, { "eor", { Family::Eor, 0 } },
				{ "andi", { Family::LogicalImmediate, 0x0200 } }, { "ori", { Family::LogicalImmediate, 0x0000 } },
				{ "eori", { Family::LogicalImmediate, 0x0A00 } },
				{ "cmp", { Family::Cmp, 0 } }, { "cmpa", { Family::CmpA, 0 } }, { "cmpi", { Family::CmpI, 0 } },
				{ "cmpm", { Family::CmpM, 0 } },
				{ "clr", { Family::Unary, 0x4200 } }, { "neg", { Family::Unary, 0x4400 } }, { "negx", { Family::Unary, 0x4000 } },
				{ "not", { Family::Unary, 0x4600 } }, { "tst", { Family::Unary, 0x4A00 } },
				{ "nbcd", { Family::ByteOperand, 0x4800 } }, { "tas", { Family::ByteOperand, 0x4AC0 } },
				// Shift base: bits 0-1 are the type (as, ls, rox, ro), bit 8 is the direction (1 = left).
				{ "asr", { Family::Shift, 0x000 } }, { "asl", { Family::Shift, 0x100 } },
				{ "lsr", { Family::Shift, 0x001 } }, { "lsl", { Family::Shift, 0x101 } },
				{ "roxr", { Family::Shift, 0x002 } }, { "roxl", { Family::Shift, 0x102 } },
				{ "ror", { Family::Shift, 0x003 } }, { "rol", { Family::Shift, 0x103 } },
				{ "btst", { Family::Bit, 0 } }, { "bchg", { Family::Bit, 1 } }, { "bclr", { Family::Bit, 2 } }, { "bset", { Family::Bit, 3 } },
				{ "bra", { Family::Branch, 0x6000 } }, { "bsr", { Family::Branch, 0x6100 } },
				{ "dbra", { Family::Dbcc, 0x51C8 } },
				{ "jmp", { Family::Control, 0x4EC0 } }, { "jsr", { Family::Control, 0x4E80 } }, { "pea", { Family::Control, 0x4840 } },
				{ "lea", { Family::Lea, 0 } }, { "chk", { Family::Chk, 0 } },
				{ "mulu", { Family::MulDiv, 0xC0C0 } }, { "muls", { Family::MulDiv, 0xC1C0 } },
				{ "divu", { Family::MulDiv, 0x80C0 } }, { "divs", { Family::MulDiv, 0x81C0 } },
				{ "exg", { Family::Exg, 0 } }, { "ext", { Family::Ext, 0 } }, { "swap", { Family::Swap, 0x4840 } },
				{ "unlk", { Family::Unlk, 0x4E58 } }, { "link", { Family::Link, 0 } },
				{ "nop", { Family::Simple, 0x4E71 } }, { "rts", { Family::Simple, 0x4E75 } }, { "rte", { Family::Simple, 0x4E73 } },
				{ "rtr", { Family::Simple, 0x4E77 } }, { "reset", { Family::Simple, 0x4E70 } }, { "trapv", { Family::Simple, 0x4E76 } },
				{ "illegal", { Family::Simple, 0x4AFC } },
				{ "stop", { Family::Stop, 0 } }, { "trap", { Family::Trap, 0 } },
			};
			for (const ConditionName& condition : c_Conditions)
			{
				std::string name = condition.Name;
				table.insert({ "s" + name, { Family::ByteOperand, static_cast<uint16_t>(0x50C0 | (condition.Code << 8)) } });
				table.insert({ "db" + name, { Family::Dbcc, static_cast<uint16_t>(0x50C8 | (condition.Code << 8)) } });
				// Bcc has no "true" and "false" forms: those encodings are BRA and BSR.
				if (condition.Code >= 2)
					table.insert({ "b" + name, { Family::Branch, static_cast<uint16_t>(0x6000 | (condition.Code << 8)) } });
			}
			return table;
		}();

		// The lookup key is short; a temporary string avoids a transparent-hash map for this cold path.
		auto iterator = s_Instructions.find(std::string(mnemonic));
		return iterator == s_Instructions.end() ? nullptr : &iterator->second;
	}

	M68000Encoder::M68000Encoder(const AssemblerOptions& options)
		: AssemblerCore(options, AssemblerCpuTraits{ true, true, false, false, 2 })
	{
	}

	bool M68000Encoder::IsInstruction(std::string_view mnemonic) const
	{
		return FindInstruction(mnemonic) != nullptr;
	}

	bool M68000Encoder::ParseRegisterAlias(std::string_view text, int64_t& value)
	{
		int number = ParseRegister(text);
		if (number < 0)
			return false;
		value = number;
		return true;
	}

	bool M68000Encoder::ParseRegisterListAlias(std::string_view text, int64_t& value)
	{
		uint16_t mask = 0;
		int number = ParseRegister(text);
		if (number >= 0)
			mask = static_cast<uint16_t>(1u << number);
		else if (!TryParseRegisterList(text, mask))
			return false;
		value = mask;
		return true;
	}

	// ---------------------------------------------------------------------------------------------------
	// Operand parsing
	// ---------------------------------------------------------------------------------------------------

	int M68000Encoder::ParseRegister(std::string_view text) const
	{
		if (text.size() == 2)
		{
			char first = ToLower(text[0]);
			char second = ToLower(text[1]);
			if (first == 'd' && second >= '0' && second <= '7')
				return second - '0';
			if (first == 'a' && second >= '0' && second <= '7')
				return 8 + (second - '0');
			if (first == 's' && second == 'p')
				return 15;
		}
		if (text.size() >= 1 && (IsAlpha(text[0]) || text[0] == '_'))
		{
			const SymbolEntry* entry = FindDefinedSymbol(text);
			if (entry != nullptr && entry->Kind == SymbolKind::Register)
				return static_cast<int>(entry->Value);
		}
		return -1;
	}

	bool M68000Encoder::ParseIndexRegister(std::string_view text, uint8_t& indexRegister, bool& indexLong) const
	{
		text = Trim(text);
		// A scale of 1 is the only one the 68000 has; accept it written out.
		if (text.size() > 2 && text.substr(text.size() - 2) == "*1")
			text = Trim(text.substr(0, text.size() - 2));
		indexLong = false;
		if (text.size() > 2 && text[text.size() - 2] == '.')
		{
			char suffix = ToLower(text.back());
			if (suffix != 'w' && suffix != 'l')
				return false;
			indexLong = suffix == 'l';
			text = text.substr(0, text.size() - 2);
		}
		int number = ParseRegister(text);
		if (number < 0)
			return false;
		indexRegister = static_cast<uint8_t>(number);
		return true;
	}

	bool M68000Encoder::TryParseRegisterList(std::string_view text, uint16_t& mask) const
	{
		mask = 0;
		if (text.empty() || !(IsAlpha(text[0]) || text[0] == '_'))
			return false;

		size_t position = 0;
		while (position <= text.size())
		{
			size_t slash = text.find('/', position);
			if (slash == std::string_view::npos)
				slash = text.size();
			std::string_view item = Trim(text.substr(position, slash - position));
			position = slash + 1;

			size_t dash = item.find('-');
			if (dash == std::string_view::npos)
			{
				int number = ParseRegister(item);
				if (number >= 0)
					mask |= static_cast<uint16_t>(1u << number);
				else
				{
					const SymbolEntry* entry = FindDefinedSymbol(item);
					if (entry == nullptr || entry->Kind != SymbolKind::RegisterList)
						return false;
					mask |= static_cast<uint16_t>(entry->Value);
				}
			}
			else
			{
				int first = ParseRegister(Trim(item.substr(0, dash)));
				int last = ParseRegister(Trim(item.substr(dash + 1)));
				if (first < 0 || last < 0)
					return false;
				if (first > last)
					std::swap(first, last);
				for (int number = first; number <= last; number++)
					mask |= static_cast<uint16_t>(1u << number);
			}
		}
		return true;
	}

	bool M68000Encoder::ParseIndirect(std::string_view prefix, const std::vector<std::string_view>& parts, Operand& operand)
	{
		// parts are the comma-separated items inside the last parentheses; prefix is the text before them.
		size_t next = 0;
		std::string_view displacement = prefix;
		if (prefix.empty() && ParseRegister(parts[0]) < 0 && !EqualsIgnoreCase(parts[0], "pc"))
			displacement = parts[next++];
		bool hasDisplacement = !displacement.empty();

		if (next >= parts.size() || parts.size() - next > 2)
		{
			Error(std::format("'{}' is not a valid addressing mode", operand.Text));
			return false;
		}

		std::string_view base = parts[next++];
		bool pcRelative = EqualsIgnoreCase(base, "pc");
		int baseRegister = pcRelative ? 0 : ParseRegister(base);
		if (!pcRelative && baseRegister < 8)
		{
			Error(std::format("'{}': the base register must be an address register or PC", operand.Text));
			return false;
		}
		operand.Register = static_cast<uint8_t>(baseRegister & 7);

		bool hasIndex = next < parts.size();
		if (hasIndex && !ParseIndexRegister(parts[next], operand.IndexRegister, operand.IndexLong))
		{
			Error(std::format("'{}' is not an index register (Dn or An with optional .w or .l)", parts[next]));
			return false;
		}

		if (hasDisplacement && !EvaluateExpression(displacement, operand.Value))
			return false;

		if (pcRelative)
		{
			operand.Kind = hasIndex ? OperandKind::PcIndex : OperandKind::PcDisplacement;
			operand.RawPcOffset = !hasDisplacement;
			return true;
		}
		if (hasIndex)
			operand.Kind = OperandKind::Index;
		else if (!hasDisplacement)
			operand.Kind = OperandKind::Indirect;
		else if (CurrentSettings().OptimizeZeroDisplacement && operand.Value.Known && operand.Value.Value == 0)
			operand.Kind = OperandKind::Indirect;
		else
			operand.Kind = OperandKind::Displacement;
		return true;
	}

	bool M68000Encoder::ParseOperand(std::string_view text, Operand& operand)
	{
		operand = {};
		text = Trim(text);
		operand.Text = text;
		if (text.empty())
		{
			Error(std::format("{}: an operand is missing", m_Mnemonic));
			return false;
		}

		if (text[0] == '#')
		{
			operand.Kind = OperandKind::Immediate;
			return EvaluateExpression(text.substr(1), operand.Value);
		}

		int number = ParseRegister(text);
		if (number >= 0)
		{
			operand.Kind = number < 8 ? OperandKind::DataRegister : OperandKind::AddressRegister;
			operand.Register = static_cast<uint8_t>(number & 7);
			return true;
		}
		if (EqualsIgnoreCase(text, "sr"))
		{
			operand.Kind = OperandKind::StatusRegister;
			return true;
		}
		if (EqualsIgnoreCase(text, "ccr"))
		{
			operand.Kind = OperandKind::ConditionCodes;
			return true;
		}
		if (EqualsIgnoreCase(text, "usp"))
		{
			operand.Kind = OperandKind::UserStackPointer;
			return true;
		}
		if (TryParseRegisterList(text, operand.RegisterMask))
		{
			operand.Kind = OperandKind::RegisterList;
			return true;
		}

		size_t size = text.size();
		if (size >= 5 && text[0] == '-' && text[1] == '(' && text.back() == ')')
		{
			int predecrement = ParseRegister(Trim(text.substr(2, size - 3)));
			if (predecrement >= 8)
			{
				operand.Kind = OperandKind::PreDecrement;
				operand.Register = static_cast<uint8_t>(predecrement & 7);
				return true;
			}
		}
		if (size >= 5 && text[0] == '(' && text[size - 2] == ')' && text.back() == '+')
		{
			int postincrement = ParseRegister(Trim(text.substr(1, size - 3)));
			if (postincrement >= 8)
			{
				operand.Kind = OperandKind::PostIncrement;
				operand.Register = static_cast<uint8_t>(postincrement & 7);
				return true;
			}
		}

		if (text.back() == ')')
		{
			// Find the '(' that the final ')' closes.
			size_t open = std::string_view::npos;
			size_t stack[32];
			uint32_t depth = 0;
			char quote = 0;
			bool balanced = true;
			for (size_t index = 0; index < size && balanced; index++)
			{
				char c = text[index];
				if (quote != 0)
				{
					if (c == quote)
						quote = 0;
				}
				else if (OpensString(text, index))
					quote = c;
				else if (c == '(')
				{
					if (depth < 32)
						stack[depth] = index;
					depth++;
				}
				else if (c == ')')
				{
					if (depth == 0)
						balanced = false;
					else
					{
						depth--;
						if (index + 1 == size && depth < 32)
							open = stack[depth];
					}
				}
			}

			if (balanced && open != std::string_view::npos)
			{
				std::string_view inner = text.substr(open + 1, size - open - 2);
				SplitOperands(inner, false, m_Parts);
				bool hasRegister = false;
				for (std::string_view part : m_Parts)
				{
					uint8_t indexRegister = 0;
					bool indexLong = false;
					if (EqualsIgnoreCase(part, "pc") || ParseIndexRegister(part, indexRegister, indexLong))
						hasRegister = true;
				}
				if (hasRegister)
					return ParseIndirect(Trim(text.substr(0, open)), m_Parts, operand);
			}
		}

		// Absolute address, with an optional .w / .l size after the expression.
		char explicitSize = 0;
		std::string_view expression = text;
		if (size > 2 && text[size - 2] == '.')
		{
			char suffix = ToLower(text.back());
			if (suffix == 'w' || suffix == 'l')
			{
				explicitSize = suffix;
				expression = text.substr(0, size - 2);
			}
		}
		if (!EvaluateExpression(expression, operand.Value))
			return false;

		if (explicitSize == 'w')
			operand.Kind = OperandKind::AbsoluteShort;
		else if (explicitSize == 'l')
			operand.Kind = OperandKind::AbsoluteLong;
		else if (CurrentSettings().OptimizeAbsoluteShort && operand.Value.Known && FitsShortAddress(operand.Value.Value))
			operand.Kind = OperandKind::AbsoluteShort;
		else
			operand.Kind = OperandKind::AbsoluteLong;
		return true;
	}

	// ---------------------------------------------------------------------------------------------------
	// Encoding helpers
	// ---------------------------------------------------------------------------------------------------

	void M68000Encoder::AppendWord(uint16_t word)
	{
		if (m_WordCount < 8)
			m_Words[m_WordCount++] = word;
	}

	void M68000Encoder::AppendImmediate(const ExpressionValue& value, uint32_t size)
	{
		int64_t minimum = size == 1 ? -0x80ll : size == 2 ? -0x8000ll : -0x80000000ll;
		int64_t maximum = size == 1 ? 0xFFll : size == 2 ? 0xFFFFll : 0xFFFFFFFFll;
		if (value.Value < minimum || value.Value > maximum)
			ValueError(value, std::format("{}: immediate value {} does not fit in {} bits", m_Mnemonic, value.Value, size * 8));

		uint32_t bits = static_cast<uint32_t>(value.Value);
		if (size == 1)
			AppendWord(static_cast<uint16_t>(bits & 0xFF));
		else if (size == 2)
			AppendWord(static_cast<uint16_t>(bits));
		else
		{
			AppendWord(static_cast<uint16_t>(bits >> 16));
			AppendWord(static_cast<uint16_t>(bits));
		}
	}

	bool M68000Encoder::EncodeEffectiveAddress(const Operand& operand, uint32_t allowedModes, uint32_t immediateSize, uint16_t& field)
	{
		uint32_t modeBit = 0;
		switch (operand.Kind)
		{
			case OperandKind::DataRegister: modeBit = c_ModeDataRegister; break;
			case OperandKind::AddressRegister: modeBit = c_ModeAddressRegister; break;
			case OperandKind::Indirect: modeBit = c_ModeIndirect; break;
			case OperandKind::PostIncrement: modeBit = c_ModePostIncrement; break;
			case OperandKind::PreDecrement: modeBit = c_ModePreDecrement; break;
			case OperandKind::Displacement: modeBit = c_ModeDisplacement; break;
			case OperandKind::Index: modeBit = c_ModeIndex; break;
			case OperandKind::AbsoluteShort: modeBit = c_ModeAbsoluteShort; break;
			case OperandKind::AbsoluteLong: modeBit = c_ModeAbsoluteLong; break;
			case OperandKind::PcDisplacement: modeBit = c_ModePcDisplacement; break;
			case OperandKind::PcIndex: modeBit = c_ModePcIndex; break;
			case OperandKind::Immediate: modeBit = c_ModeImmediate; break;
			default: break;
		}
		if ((modeBit & allowedModes) == 0)
		{
			Error(std::format("{}: addressing mode of '{}' is not allowed here", m_Mnemonic, operand.Text));
			return false;
		}

		int64_t value = operand.Value.Value;
		uint16_t indexWord = static_cast<uint16_t>((operand.IndexRegister << 12) | (operand.IndexLong ? 0x0800 : 0));
		switch (operand.Kind)
		{
			case OperandKind::DataRegister: field = operand.Register; break;
			case OperandKind::AddressRegister: field = 0x08 | operand.Register; break;
			case OperandKind::Indirect: field = 0x10 | operand.Register; break;
			case OperandKind::PostIncrement: field = 0x18 | operand.Register; break;
			case OperandKind::PreDecrement: field = 0x20 | operand.Register; break;
			case OperandKind::Displacement:
				field = 0x28 | operand.Register;
				if (value < -0x8000 || value > 0xFFFF)
					ValueError(operand.Value, std::format("{}: displacement {} does not fit in 16 bits", m_Mnemonic, value));
				else if (value > 0x7FFF)
					ValueWarning(operand.Value, std::format("{}: displacement ${:X} is taken as the negative value {}", m_Mnemonic, value, value - 0x10000));
				AppendWord(static_cast<uint16_t>(value));
				break;
			case OperandKind::Index:
				field = 0x30 | operand.Register;
				if (value < -0x80 || value > 0xFF)
					ValueError(operand.Value, std::format("{}: index displacement {} does not fit in 8 bits", m_Mnemonic, value));
				else if (value > 0x7F)
					ValueWarning(operand.Value, std::format("{}: index displacement ${:X} is taken as the negative value {}", m_Mnemonic, value, value - 0x100));
				AppendWord(static_cast<uint16_t>(indexWord | (value & 0xFF)));
				break;
			case OperandKind::AbsoluteShort:
			{
				field = 0x38;
				bool fits = (value >= -0x8000 && value <= 0xFFFF) || (value >= 0xFF8000 && value <= 0xFFFFFF) || (value >= 0xFFFF8000ll && value <= 0xFFFFFFFFll);
				if (!fits)
					ValueError(operand.Value, std::format("{}: address ${:X} cannot be reached with short absolute addressing", m_Mnemonic, static_cast<uint64_t>(value)));
				AppendWord(static_cast<uint16_t>(value));
				break;
			}
			case OperandKind::AbsoluteLong:
				field = 0x39;
				if (value < -0x80000000ll || value > 0xFFFFFFFFll)
					ValueError(operand.Value, std::format("{}: address {} does not fit in 32 bits", m_Mnemonic, value));
				AppendWord(static_cast<uint16_t>(static_cast<uint32_t>(value) >> 16));
				AppendWord(static_cast<uint16_t>(value));
				break;
			case OperandKind::PcDisplacement:
			case OperandKind::PcIndex:
			{
				// The displacement is relative to the address of the extension word.
				int64_t offset = operand.RawPcOffset ? 0 : value - (ProgramCounter() + 2 * static_cast<int64_t>(m_WordCount));
				if (operand.Kind == OperandKind::PcDisplacement)
				{
					field = 0x3A;
					if (offset < -0x8000 || offset > 0x7FFF)
						ValueError(operand.Value, std::format("{}: PC-relative target is out of range ({} bytes away)", m_Mnemonic, offset));
					AppendWord(static_cast<uint16_t>(offset));
				}
				else
				{
					field = 0x3B;
					if (offset < -0x80 || offset > 0x7F)
						ValueError(operand.Value, std::format("{}: PC-relative indexed target is out of range ({} bytes away)", m_Mnemonic, offset));
					AppendWord(static_cast<uint16_t>(indexWord | (offset & 0xFF)));
				}
				break;
			}
			case OperandKind::Immediate:
				field = 0x3C;
				AppendImmediate(operand.Value, immediateSize);
				break;
			default:
				break;
		}
		return true;
	}

	bool M68000Encoder::RequireOperands(uint32_t count)
	{
		if (m_OperandCount == count)
			return true;
		Error(std::format("{} needs {} operand{}, {} given", m_Mnemonic, count, count == 1 ? "" : "s", m_OperandCount));
		return false;
	}

	bool M68000Encoder::ResolveSize(char size, std::string_view allowed, char defaultSize, char& resolved)
	{
		if (size == 0)
		{
			resolved = defaultSize;
			return true;
		}
		// ".s" is only a size for branches.
		if (allowed.find(size) == std::string_view::npos)
		{
			Error(std::format("{}: size .{} is not valid for this instruction", m_Mnemonic, size));
			return false;
		}
		resolved = size;
		return true;
	}

	bool M68000Encoder::RequireKind(const Operand& operand, OperandKind kind, const char* description)
	{
		if (operand.Kind == kind)
			return true;
		Error(std::format("{}: '{}' must be {}", m_Mnemonic, operand.Text, description));
		return false;
	}

	bool M68000Encoder::RegisterMaskOf(const Operand& operand, uint16_t& mask) const
	{
		switch (operand.Kind)
		{
			case OperandKind::RegisterList: mask = operand.RegisterMask; return true;
			case OperandKind::DataRegister: mask = static_cast<uint16_t>(1u << operand.Register); return true;
			case OperandKind::AddressRegister: mask = static_cast<uint16_t>(0x100u << operand.Register); return true;
			default: return false;
		}
	}

	// ---------------------------------------------------------------------------------------------------
	// Instruction dispatch
	// ---------------------------------------------------------------------------------------------------

	void M68000Encoder::AssembleInstruction(std::string_view mnemonic, char size, std::string_view operandField)
	{
		const InstructionInfo* info = FindInstruction(mnemonic);
		if (info == nullptr)
			return;
		m_Mnemonic = mnemonic;

		// Text after an instruction that takes no operands is a comment, as in asm68k and vasm.
		if (info->Group == Family::Simple)
			operandField = {};
		SplitOperands(operandField, true, m_OperandTexts);
		if (m_OperandTexts.size() > 2)
		{
			Error(std::format("{}: too many operands", mnemonic));
			return;
		}
		m_OperandCount = static_cast<uint32_t>(m_OperandTexts.size());
		for (uint32_t index = 0; index < m_OperandCount; index++)
		{
			if (!ParseOperand(m_OperandTexts[index], m_Operand[index]))
				return;
		}

		// Word 0 is the opcode; handlers append extension words and store the opcode last. A handler that
		// reports a structural error leaves m_WordCount at 0 and nothing is emitted.
		m_WordCount = 1;
		m_Words[0] = 0;

		switch (info->Group)
		{
			case Family::Move: EncodeMove(size); break;
			case Family::MoveA: EncodeMoveA(size); break;
			case Family::MoveQ: EncodeMoveQ(size); break;
			case Family::MoveM: EncodeMoveM(size); break;
			case Family::MoveP: EncodeMoveP(size); break;
			case Family::AddSub: EncodeAddSub(info->Base, size); break;
			case Family::AddSubA: EncodeAddSubA(info->Base, size); break;
			case Family::AddSubI: EncodeAddSubI(info->Base, size); break;
			case Family::AddSubQ: EncodeAddSubQ(info->Base, size); break;
			case Family::AddSubX: EncodeExtended(info->Base, size, true); break;
			case Family::Bcd: EncodeExtended(info->Base, size, false); break;
			case Family::AndOr: EncodeAndOr(info->Base, size); break;
			case Family::Eor: EncodeEor(size); break;
			case Family::LogicalImmediate: EncodeLogicalImmediate(info->Base, size); break;
			case Family::Cmp: EncodeCmp(size); break;
			case Family::CmpA: EncodeCmpA(size); break;
			case Family::CmpI: EncodeCmpI(size); break;
			case Family::CmpM: EncodeCmpM(size); break;
			case Family::Unary: EncodeUnary(info->Base, size); break;
			case Family::ByteOperand: EncodeByteOperand(info->Base, size); break;
			case Family::Shift: EncodeShift(info->Base, size); break;
			case Family::Bit: EncodeBit(info->Base, size); break;
			case Family::Branch: EncodeBranch(info->Base, size); break;
			case Family::Dbcc: EncodeDbcc(info->Base, size); break;
			case Family::Control: EncodeControl(info->Base, size); break;
			case Family::Lea: EncodeLea(size); break;
			case Family::MulDiv:
			case Family::Chk: EncodeMulDiv(info->Group == Family::Chk ? 0x4180 : info->Base, size); break;
			case Family::Exg: EncodeExg(size); break;
			case Family::Ext:
			case Family::Swap:
			case Family::Unlk:
			case Family::Simple: EncodeRegisterOnly(info->Group, info->Base, size); break;
			case Family::Link: EncodeLink(size); break;
			case Family::Stop: EncodeStop(size); break;
			case Family::Trap: EncodeTrap(size); break;
		}

		for (uint32_t index = 0; index < m_WordCount; index++)
		{
			EmitByte(static_cast<uint8_t>(m_Words[index] >> 8));
			EmitByte(static_cast<uint8_t>(m_Words[index]));
		}
	}

	// ---------------------------------------------------------------------------------------------------
	// MOVE family
	// ---------------------------------------------------------------------------------------------------

	void M68000Encoder::EncodeMove(char size)
	{
		m_WordCount = 0;
		if (!RequireOperands(2))
			return;
		const Operand& source = m_Operand[0];
		const Operand& destination = m_Operand[1];
		m_WordCount = 1;
		uint16_t field = 0;
		char resolved = 'w';

		// MOVE to and from the status registers
		if (source.Kind == OperandKind::StatusRegister || destination.Kind == OperandKind::StatusRegister
			|| destination.Kind == OperandKind::ConditionCodes)
		{
			bool valid = ResolveSize(size, destination.Kind == OperandKind::ConditionCodes ? "bw" : "w", 'w', resolved);
			if (valid && source.Kind == OperandKind::StatusRegister)
			{
				valid = EncodeEffectiveAddress(destination, c_ModesDataAlterable, 2, field);
				m_Words[0] = static_cast<uint16_t>(0x40C0 | field);
			}
			else if (valid)
			{
				valid = EncodeEffectiveAddress(source, c_ModesData, 2, field);
				m_Words[0] = static_cast<uint16_t>((destination.Kind == OperandKind::StatusRegister ? 0x46C0 : 0x44C0) | field);
			}
			if (!valid)
				m_WordCount = 0;
			return;
		}
		if (source.Kind == OperandKind::ConditionCodes)
		{
			Error("move from CCR does not exist on the 68000 (use move sr,<ea>)");
			m_WordCount = 0;
			return;
		}
		if (source.Kind == OperandKind::UserStackPointer || destination.Kind == OperandKind::UserStackPointer)
		{
			const Operand& other = source.Kind == OperandKind::UserStackPointer ? destination : source;
			if (!ResolveSize(size, "l", 'l', resolved) || !RequireKind(other, OperandKind::AddressRegister, "an address register"))
			{
				m_WordCount = 0;
				return;
			}
			m_Words[0] = static_cast<uint16_t>((source.Kind == OperandKind::UserStackPointer ? 0x4E68 : 0x4E60) | other.Register);
			return;
		}

		if (destination.Kind == OperandKind::AddressRegister)
		{
			EncodeMoveA(size);
			return;
		}

		if (!ResolveSize(size, "bwl", 'w', resolved))
		{
			m_WordCount = 0;
			return;
		}
		// For a long move #$FFFFFFFF is the same value as #-1.
		int64_t quickValue = source.Value.Value >= 0x80000000ll && source.Value.Value <= 0xFFFFFFFFll ? source.Value.Value - 0x100000000ll : source.Value.Value;
		if (resolved == 'l' && CurrentSettings().OptimizeMoveQuick && source.Kind == OperandKind::Immediate && source.Value.Known
			&& quickValue >= -128 && quickValue <= 127 && destination.Kind == OperandKind::DataRegister)
		{
			m_Words[0] = static_cast<uint16_t>(0x7000 | (destination.Register << 9) | (source.Value.Value & 0xFF));
			return;
		}

		uint32_t sourceModes = resolved == 'b' ? c_ModesData : c_ModesAll;
		uint16_t destinationField = 0;
		if (!EncodeEffectiveAddress(source, sourceModes, SizeBytes(resolved), field)
			|| !EncodeEffectiveAddress(destination, c_ModesDataAlterable, 0, destinationField))
		{
			m_WordCount = 0;
			return;
		}
		uint16_t sizeField = resolved == 'b' ? 1 : resolved == 'w' ? 3 : 2;
		m_Words[0] = static_cast<uint16_t>((sizeField << 12) | ((destinationField & 7) << 9) | ((destinationField >> 3) << 6) | field);
	}

	void M68000Encoder::EncodeMoveA(char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(2) || !ResolveSize(size, "wl", 'w', resolved) || !RequireKind(m_Operand[1], OperandKind::AddressRegister, "an address register"))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		if (!EncodeEffectiveAddress(m_Operand[0], c_ModesAll, SizeBytes(resolved), field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(((resolved == 'w' ? 3 : 2) << 12) | (m_Operand[1].Register << 9) | 0x0040 | field);
	}

	void M68000Encoder::EncodeMoveQ(char size)
	{
		m_WordCount = 0;
		char resolved = 'l';
		if (!RequireOperands(2) || !ResolveSize(size, "l", 'l', resolved) || !RequireKind(m_Operand[0], OperandKind::Immediate, "an immediate value")
			|| !RequireKind(m_Operand[1], OperandKind::DataRegister, "a data register"))
			return;
		m_WordCount = 1;
		const ExpressionValue& value = m_Operand[0].Value;
		bool negativeLong = value.Value >= 0xFFFFFF80ll && value.Value <= 0xFFFFFFFFll;
		if (value.Value >= 0x80 && value.Value <= 0xFF)
			ValueWarning(value, std::format("moveq: ${:X} is sign-extended to ${:X}", value.Value, static_cast<uint32_t>(value.Value | 0xFFFFFF00ll)));
		else if ((value.Value < -0x80 || value.Value > 0x7F) && !negativeLong)
			ValueError(value, std::format("moveq: value {} does not fit in 8 bits", value.Value));
		m_Words[0] = static_cast<uint16_t>(0x7000 | (m_Operand[1].Register << 9) | (value.Value & 0xFF));
	}

	void M68000Encoder::EncodeMoveM(char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(2) || !ResolveSize(size, "wl", 'w', resolved))
			return;

		uint16_t mask = 0;
		uint16_t field = 0;
		uint16_t sizeBit = resolved == 'l' ? 0x0040 : 0;
		bool firstIsList = RegisterMaskOf(m_Operand[0], mask);
		uint16_t otherMask = 0;
		bool secondIsList = RegisterMaskOf(m_Operand[1], otherMask);
		if (firstIsList == secondIsList)
		{
			Error("movem needs a register list on one side and a memory operand on the other");
			return;
		}

		m_WordCount = 2;
		if (firstIsList)
		{
			const Operand& destination = m_Operand[1];
			if (destination.Kind == OperandKind::PreDecrement)
			{
				// With -(An) the mask is stored in reverse: bit 0 is A7, bit 15 is D0.
				uint16_t reversed = 0;
				for (uint32_t bit = 0; bit < 16; bit++)
				{
					if ((mask & (1u << bit)) != 0)
						reversed |= static_cast<uint16_t>(0x8000u >> bit);
				}
				mask = reversed;
			}
			m_Words[1] = mask;
			if (!EncodeEffectiveAddress(destination, c_ModesControlAlterable | c_ModePreDecrement, 0, field))
			{
				m_WordCount = 0;
				return;
			}
			m_Words[0] = static_cast<uint16_t>(0x4880 | sizeBit | field);
		}
		else
		{
			m_Words[1] = otherMask;
			if (!EncodeEffectiveAddress(m_Operand[0], c_ModesControl | c_ModePostIncrement, 0, field))
			{
				m_WordCount = 0;
				return;
			}
			m_Words[0] = static_cast<uint16_t>(0x4C80 | sizeBit | field);
		}
	}

	void M68000Encoder::EncodeMoveP(char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(2) || !ResolveSize(size, "wl", 'w', resolved))
			return;
		bool toMemory = m_Operand[0].Kind == OperandKind::DataRegister;
		const Operand& data = toMemory ? m_Operand[0] : m_Operand[1];
		const Operand& memory = toMemory ? m_Operand[1] : m_Operand[0];
		if (data.Kind != OperandKind::DataRegister || (memory.Kind != OperandKind::Displacement && memory.Kind != OperandKind::Indirect))
		{
			Error("movep needs a data register and a d16(An) operand");
			return;
		}
		m_WordCount = 1;
		uint16_t mode = static_cast<uint16_t>((toMemory ? 6 : 4) | (resolved == 'l' ? 1 : 0));
		m_Words[0] = static_cast<uint16_t>(0x0008 | (data.Register << 9) | (mode << 6) | memory.Register);
		int64_t displacement = memory.Kind == OperandKind::Displacement ? memory.Value.Value : 0;
		if (displacement < -0x8000 || displacement > 0x7FFF)
			ValueError(memory.Value, std::format("movep: displacement {} does not fit in 16 bits", displacement));
		AppendWord(static_cast<uint16_t>(displacement));
	}

	// ---------------------------------------------------------------------------------------------------
	// Arithmetic
	// ---------------------------------------------------------------------------------------------------

	void M68000Encoder::EncodeAddSub(uint16_t base, char size)
	{
		m_WordCount = 0;
		if (!RequireOperands(2))
			return;
		const Operand& source = m_Operand[0];
		const Operand& destination = m_Operand[1];
		bool isSubtract = base == 0x9000;

		bool quickEnabled = isSubtract ? CurrentSettings().OptimizeSubQuick : CurrentSettings().OptimizeAddQuick;
		bool quick = quickEnabled && source.Kind == OperandKind::Immediate && source.Value.Known && source.Value.Value >= 1 && source.Value.Value <= 8;
		// A byte-sized quick form does not exist for address registers; leave that to ADDA to report.
		if (quick && !(destination.Kind == OperandKind::AddressRegister && size == 'b'))
		{
			EncodeAddSubQ(isSubtract ? 0x5100 : 0x5000, size);
			return;
		}
		if (destination.Kind == OperandKind::AddressRegister)
		{
			EncodeAddSubA(base, size);
			return;
		}
		if (source.Kind == OperandKind::Immediate)
		{
			EncodeAddSubI(isSubtract ? 0x0400 : 0x0600, size);
			return;
		}

		char resolved = 'w';
		if (!ResolveSize(size, "bwl", 'w', resolved))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		bool valid = false;
		if (destination.Kind == OperandKind::DataRegister)
		{
			valid = EncodeEffectiveAddress(source, resolved == 'b' ? c_ModesData : c_ModesAll, SizeBytes(resolved), field);
			m_Words[0] = static_cast<uint16_t>(base | (destination.Register << 9) | (SizeBits(resolved) << 6) | field);
		}
		else if (source.Kind == OperandKind::DataRegister)
		{
			valid = EncodeEffectiveAddress(destination, c_ModesMemoryAlterable, 0, field);
			m_Words[0] = static_cast<uint16_t>(base | 0x0100 | (source.Register << 9) | (SizeBits(resolved) << 6) | field);
		}
		else
			Error(std::format("{}: one operand must be a data register (or the source an immediate value)", m_Mnemonic));
		if (!valid)
			m_WordCount = 0;
	}

	void M68000Encoder::EncodeAddSubA(uint16_t base, char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(2) || !ResolveSize(size, "wl", 'w', resolved) || !RequireKind(m_Operand[1], OperandKind::AddressRegister, "an address register"))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		if (!EncodeEffectiveAddress(m_Operand[0], c_ModesAll, SizeBytes(resolved), field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(base | (m_Operand[1].Register << 9) | (resolved == 'l' ? 0x01C0 : 0x00C0) | field);
	}

	void M68000Encoder::EncodeAddSubI(uint16_t base, char size)
	{
		m_WordCount = 0;
		if (!RequireOperands(2) || !RequireKind(m_Operand[0], OperandKind::Immediate, "an immediate value"))
			return;
		if (m_Operand[1].Kind == OperandKind::AddressRegister)
		{
			EncodeAddSubA(base == 0x0600 ? 0xD000 : 0x9000, size);
			return;
		}
		char resolved = 'w';
		if (!ResolveSize(size, "bwl", 'w', resolved))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		AppendImmediate(m_Operand[0].Value, SizeBytes(resolved));
		if (!EncodeEffectiveAddress(m_Operand[1], c_ModesDataAlterable, 0, field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(base | (SizeBits(resolved) << 6) | field);
	}

	void M68000Encoder::EncodeAddSubQ(uint16_t base, char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(2) || !ResolveSize(size, "bwl", 'w', resolved) || !RequireKind(m_Operand[0], OperandKind::Immediate, "an immediate value"))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		const ExpressionValue& value = m_Operand[0].Value;
		if (value.Value < 1 || value.Value > 8)
			ValueError(value, std::format("{}: quick value {} is not in the range 1-8", m_Mnemonic, value.Value));
		uint32_t modes = resolved == 'b' ? c_ModesDataAlterable : c_ModesAlterable;
		if (!EncodeEffectiveAddress(m_Operand[1], modes, 0, field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(base | ((value.Value & 7) << 9) | (SizeBits(resolved) << 6) | field);
	}

	void M68000Encoder::EncodeExtended(uint16_t base, char size, bool hasSize)
	{
		// ADDX, SUBX, ABCD, SBCD: Dy,Dx or -(Ay),-(Ax)
		m_WordCount = 0;
		char resolved = 'b';
		if (!RequireOperands(2) || !ResolveSize(size, hasSize ? "bwl" : "b", hasSize ? 'w' : 'b', resolved))
			return;
		const Operand& source = m_Operand[0];
		const Operand& destination = m_Operand[1];
		bool registers = source.Kind == OperandKind::DataRegister && destination.Kind == OperandKind::DataRegister;
		bool memory = source.Kind == OperandKind::PreDecrement && destination.Kind == OperandKind::PreDecrement;
		if (!registers && !memory)
		{
			Error(std::format("{} needs Dy,Dx or -(Ay),-(Ax)", m_Mnemonic));
			return;
		}
		m_WordCount = 1;
		uint16_t sizeBits = hasSize ? static_cast<uint16_t>(SizeBits(resolved) << 6) : 0;
		m_Words[0] = static_cast<uint16_t>(base | (destination.Register << 9) | sizeBits | (memory ? 0x0008 : 0) | source.Register);
	}

	void M68000Encoder::EncodeMulDiv(uint16_t base, char size)
	{
		// MULU, MULS, DIVU, DIVS and CHK: <ea>,Dn with a word operand
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(2) || !ResolveSize(size, "w", 'w', resolved) || !RequireKind(m_Operand[1], OperandKind::DataRegister, "a data register"))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		if (!EncodeEffectiveAddress(m_Operand[0], c_ModesData, 2, field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(base | (m_Operand[1].Register << 9) | field);
	}

	// ---------------------------------------------------------------------------------------------------
	// Logic and compare
	// ---------------------------------------------------------------------------------------------------

	void M68000Encoder::EncodeAndOr(uint16_t base, char size)
	{
		m_WordCount = 0;
		if (!RequireOperands(2))
			return;
		const Operand& source = m_Operand[0];
		const Operand& destination = m_Operand[1];
		if (source.Kind == OperandKind::Immediate)
		{
			EncodeLogicalImmediate(base == 0xC000 ? 0x0200 : 0x0000, size);
			return;
		}

		char resolved = 'w';
		if (!ResolveSize(size, "bwl", 'w', resolved))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		bool valid = false;
		if (destination.Kind == OperandKind::DataRegister)
		{
			valid = EncodeEffectiveAddress(source, c_ModesData, SizeBytes(resolved), field);
			m_Words[0] = static_cast<uint16_t>(base | (destination.Register << 9) | (SizeBits(resolved) << 6) | field);
		}
		else if (source.Kind == OperandKind::DataRegister)
		{
			valid = EncodeEffectiveAddress(destination, c_ModesMemoryAlterable, 0, field);
			m_Words[0] = static_cast<uint16_t>(base | 0x0100 | (source.Register << 9) | (SizeBits(resolved) << 6) | field);
		}
		else
			Error(std::format("{}: one operand must be a data register (or the source an immediate value)", m_Mnemonic));
		if (!valid)
			m_WordCount = 0;
	}

	void M68000Encoder::EncodeEor(char size)
	{
		m_WordCount = 0;
		if (!RequireOperands(2))
			return;
		if (m_Operand[0].Kind == OperandKind::Immediate)
		{
			EncodeLogicalImmediate(0x0A00, size);
			return;
		}
		char resolved = 'w';
		if (!ResolveSize(size, "bwl", 'w', resolved) || !RequireKind(m_Operand[0], OperandKind::DataRegister, "a data register or an immediate value"))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		if (!EncodeEffectiveAddress(m_Operand[1], c_ModesDataAlterable, 0, field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(0xB100 | (m_Operand[0].Register << 9) | (SizeBits(resolved) << 6) | field);
	}

	void M68000Encoder::EncodeLogicalImmediate(uint16_t base, char size)
	{
		// ANDI, ORI, EORI, including the forms that change CCR and SR
		m_WordCount = 0;
		if (!RequireOperands(2) || !RequireKind(m_Operand[0], OperandKind::Immediate, "an immediate value"))
			return;
		const Operand& destination = m_Operand[1];
		char resolved = 'w';
		if (destination.Kind == OperandKind::ConditionCodes || destination.Kind == OperandKind::StatusRegister)
		{
			bool toStatus = destination.Kind == OperandKind::StatusRegister;
			if (!ResolveSize(size, toStatus ? "w" : "b", toStatus ? 'w' : 'b', resolved))
				return;
			m_WordCount = 1;
			m_Words[0] = static_cast<uint16_t>(base | (toStatus ? 0x007C : 0x003C));
			AppendImmediate(m_Operand[0].Value, toStatus ? 2 : 1);
			return;
		}

		if (!ResolveSize(size, "bwl", 'w', resolved))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		AppendImmediate(m_Operand[0].Value, SizeBytes(resolved));
		if (!EncodeEffectiveAddress(destination, c_ModesDataAlterable, 0, field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(base | (SizeBits(resolved) << 6) | field);
	}

	void M68000Encoder::EncodeCmp(char size)
	{
		m_WordCount = 0;
		if (!RequireOperands(2))
			return;
		const Operand& source = m_Operand[0];
		const Operand& destination = m_Operand[1];
		if (destination.Kind == OperandKind::AddressRegister)
		{
			EncodeCmpA(size);
			return;
		}
		if (source.Kind == OperandKind::Immediate)
		{
			EncodeCmpI(size);
			return;
		}
		if (source.Kind == OperandKind::PostIncrement && destination.Kind == OperandKind::PostIncrement)
		{
			EncodeCmpM(size);
			return;
		}

		char resolved = 'w';
		if (!ResolveSize(size, "bwl", 'w', resolved) || !RequireKind(destination, OperandKind::DataRegister, "a data or address register"))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		if (!EncodeEffectiveAddress(source, resolved == 'b' ? c_ModesData : c_ModesAll, SizeBytes(resolved), field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(0xB000 | (destination.Register << 9) | (SizeBits(resolved) << 6) | field);
	}

	void M68000Encoder::EncodeCmpA(char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(2) || !ResolveSize(size, "wl", 'w', resolved) || !RequireKind(m_Operand[1], OperandKind::AddressRegister, "an address register"))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		if (!EncodeEffectiveAddress(m_Operand[0], c_ModesAll, SizeBytes(resolved), field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(0xB000 | (m_Operand[1].Register << 9) | (resolved == 'l' ? 0x01C0 : 0x00C0) | field);
	}

	void M68000Encoder::EncodeCmpI(char size)
	{
		m_WordCount = 0;
		if (!RequireOperands(2) || !RequireKind(m_Operand[0], OperandKind::Immediate, "an immediate value"))
			return;
		if (m_Operand[1].Kind == OperandKind::AddressRegister)
		{
			EncodeCmpA(size);
			return;
		}
		char resolved = 'w';
		if (!ResolveSize(size, "bwl", 'w', resolved))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		AppendImmediate(m_Operand[0].Value, SizeBytes(resolved));
		if (!EncodeEffectiveAddress(m_Operand[1], c_ModesDataAlterable, 0, field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(0x0C00 | (SizeBits(resolved) << 6) | field);
	}

	void M68000Encoder::EncodeCmpM(char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(2) || !ResolveSize(size, "bwl", 'w', resolved) || !RequireKind(m_Operand[0], OperandKind::PostIncrement, "(An)+")
			|| !RequireKind(m_Operand[1], OperandKind::PostIncrement, "(An)+"))
			return;
		m_WordCount = 1;
		m_Words[0] = static_cast<uint16_t>(0xB108 | (m_Operand[1].Register << 9) | (SizeBits(resolved) << 6) | m_Operand[0].Register);
	}

	// ---------------------------------------------------------------------------------------------------
	// Single-operand instructions, shifts and bit operations
	// ---------------------------------------------------------------------------------------------------

	void M68000Encoder::EncodeUnary(uint16_t base, char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(1) || !ResolveSize(size, "bwl", 'w', resolved))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		if (!EncodeEffectiveAddress(m_Operand[0], c_ModesDataAlterable, 0, field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(base | (SizeBits(resolved) << 6) | field);
	}

	void M68000Encoder::EncodeByteOperand(uint16_t base, char size)
	{
		// NBCD, TAS and Scc always work on a byte.
		m_WordCount = 0;
		char resolved = 'b';
		if (!RequireOperands(1) || !ResolveSize(size, "b", 'b', resolved))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		if (!EncodeEffectiveAddress(m_Operand[0], c_ModesDataAlterable, 0, field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(base | field);
	}

	void M68000Encoder::EncodeShift(uint16_t typeAndDirection, char size)
	{
		m_WordCount = 0;
		uint16_t type = typeAndDirection & 3;
		uint16_t direction = typeAndDirection & 0x100;
		char resolved = 'w';

		if (m_OperandCount == 1 && m_Operand[0].Kind != OperandKind::DataRegister)
		{
			// Memory form: one bit, word only.
			if (!ResolveSize(size, "w", 'w', resolved))
				return;
			m_WordCount = 1;
			uint16_t field = 0;
			if (!EncodeEffectiveAddress(m_Operand[0], c_ModesMemoryAlterable, 0, field))
			{
				m_WordCount = 0;
				return;
			}
			m_Words[0] = static_cast<uint16_t>(0xE0C0 | (type << 9) | direction | field);
			return;
		}

		if (m_OperandCount != 1 && !RequireOperands(2))
			return;
		if (!ResolveSize(size, "bwl", 'w', resolved))
			return;
		const Operand& destination = m_Operand[m_OperandCount - 1];
		if (!RequireKind(destination, OperandKind::DataRegister, "a data register"))
			return;

		uint16_t count = 1;
		uint16_t registerCount = 0;
		if (m_OperandCount == 2)
		{
			const Operand& source = m_Operand[0];
			if (source.Kind == OperandKind::DataRegister)
			{
				count = source.Register;
				registerCount = 0x0020;
			}
			else if (source.Kind == OperandKind::Immediate)
			{
				if (source.Value.Value < 1 || source.Value.Value > 8)
					ValueError(source.Value, std::format("{}: shift count {} is not in the range 1-8", m_Mnemonic, source.Value.Value));
				count = static_cast<uint16_t>(source.Value.Value & 7);
			}
			else
			{
				Error(std::format("{}: the shift count must be a data register or an immediate value", m_Mnemonic));
				return;
			}
		}
		m_WordCount = 1;
		m_Words[0] = static_cast<uint16_t>(0xE000 | (count << 9) | direction | (SizeBits(resolved) << 6) | registerCount | (type << 3) | destination.Register);
	}

	void M68000Encoder::EncodeBit(uint16_t type, char size)
	{
		m_WordCount = 0;
		char resolved = 'b';
		// The operation is long on a data register and byte on memory; a suffix is accepted and not needed.
		if (!RequireOperands(2) || !ResolveSize(size, "bl", 'b', resolved))
			return;
		const Operand& source = m_Operand[0];
		const Operand& destination = m_Operand[1];
		bool isTest = type == 0;
		m_WordCount = 1;
		uint16_t field = 0;

		if (source.Kind == OperandKind::DataRegister)
		{
			if (!EncodeEffectiveAddress(destination, isTest ? c_ModesData : c_ModesDataAlterable, 1, field))
			{
				m_WordCount = 0;
				return;
			}
			m_Words[0] = static_cast<uint16_t>(0x0100 | (source.Register << 9) | (type << 6) | field);
			return;
		}
		if (source.Kind != OperandKind::Immediate)
		{
			Error(std::format("{}: the bit number must be a data register or an immediate value", m_Mnemonic));
			m_WordCount = 0;
			return;
		}

		int64_t limit = destination.Kind == OperandKind::DataRegister ? 31 : 7;
		if (source.Value.Value < 0 || source.Value.Value > 255)
			ValueError(source.Value, std::format("{}: bit number {} is out of range", m_Mnemonic, source.Value.Value));
		else if (source.Value.Value > limit)
			ValueWarning(source.Value, std::format("{}: bit number {} is taken modulo {}", m_Mnemonic, source.Value.Value, limit + 1));
		AppendWord(static_cast<uint16_t>(source.Value.Value & 0xFF));
		if (!EncodeEffectiveAddress(destination, isTest ? (c_ModesData & ~c_ModeImmediate) : c_ModesDataAlterable, 1, field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(0x0800 | (type << 6) | field);
	}

	// ---------------------------------------------------------------------------------------------------
	// Program control
	// ---------------------------------------------------------------------------------------------------

	void M68000Encoder::EncodeBranch(uint16_t base, char size)
	{
		m_WordCount = 0;
		if (!RequireOperands(1))
			return;
		const Operand& target = m_Operand[0];
		if (target.Kind != OperandKind::AbsoluteShort && target.Kind != OperandKind::AbsoluteLong)
		{
			Error(std::format("{}: the target must be an address", m_Mnemonic));
			return;
		}
		if (size == 'l')
		{
			Error(std::format("{}: 32-bit branches do not exist on the 68000", m_Mnemonic));
			return;
		}

		int64_t displacement = target.Value.Value - (ProgramCounter() + 2);
		bool isShort = size == 's' || size == 'b';
		if (size == 0)
		{
			// Only a target that is already defined (a backward branch) may choose the short form: its distance
			// is final. Forward branches stay word sized so no later pass can change a size.
			isShort = CurrentSettings().OptimizeBackwardBranches && target.Value.Known && displacement >= -128 && displacement <= 127 && displacement != 0;
		}

		m_WordCount = 1;
		if (isShort)
		{
			if (displacement == 0)
				ValueError(target.Value, std::format("{}: a short branch cannot target the next instruction", m_Mnemonic));
			else if (displacement < -128 || displacement > 127)
				ValueError(target.Value, std::format("{}: short branch out of range ({} bytes; the limit is -128 to 127)", m_Mnemonic, displacement));
			m_Words[0] = static_cast<uint16_t>(base | (displacement & 0xFF));
		}
		else
		{
			if (displacement < -0x8000 || displacement > 0x7FFF)
				ValueError(target.Value, std::format("{}: branch out of range ({} bytes; the limit is -32768 to 32767)", m_Mnemonic, displacement));
			m_Words[0] = base;
			AppendWord(static_cast<uint16_t>(displacement));
		}
	}

	void M68000Encoder::EncodeDbcc(uint16_t base, char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(2) || !ResolveSize(size, "w", 'w', resolved) || !RequireKind(m_Operand[0], OperandKind::DataRegister, "a data register"))
			return;
		const Operand& target = m_Operand[1];
		if (target.Kind != OperandKind::AbsoluteShort && target.Kind != OperandKind::AbsoluteLong)
		{
			Error(std::format("{}: the target must be an address", m_Mnemonic));
			return;
		}
		m_WordCount = 1;
		int64_t displacement = target.Value.Value - (ProgramCounter() + 2);
		if (displacement < -0x8000 || displacement > 0x7FFF)
			ValueError(target.Value, std::format("{}: branch out of range ({} bytes; the limit is -32768 to 32767)", m_Mnemonic, displacement));
		m_Words[0] = static_cast<uint16_t>(base | m_Operand[0].Register);
		AppendWord(static_cast<uint16_t>(displacement));
	}

	void M68000Encoder::EncodeControl(uint16_t base, char size)
	{
		// JMP, JSR, PEA
		m_WordCount = 0;
		char resolved = 'l';
		if (!RequireOperands(1) || !ResolveSize(size, base == 0x4840 ? "l" : "", 'l', resolved))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		if (!EncodeEffectiveAddress(m_Operand[0], c_ModesControl, 0, field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(base | field);
	}

	void M68000Encoder::EncodeLea(char size)
	{
		m_WordCount = 0;
		char resolved = 'l';
		if (!RequireOperands(2) || !ResolveSize(size, "l", 'l', resolved) || !RequireKind(m_Operand[1], OperandKind::AddressRegister, "an address register"))
			return;
		m_WordCount = 1;
		uint16_t field = 0;
		if (!EncodeEffectiveAddress(m_Operand[0], c_ModesControl, 0, field))
		{
			m_WordCount = 0;
			return;
		}
		m_Words[0] = static_cast<uint16_t>(0x41C0 | (m_Operand[1].Register << 9) | field);
	}

	void M68000Encoder::EncodeExg(char size)
	{
		m_WordCount = 0;
		char resolved = 'l';
		if (!RequireOperands(2) || !ResolveSize(size, "l", 'l', resolved))
			return;
		const Operand& first = m_Operand[0];
		const Operand& second = m_Operand[1];
		bool firstData = first.Kind == OperandKind::DataRegister;
		bool secondData = second.Kind == OperandKind::DataRegister;
		bool firstAddress = first.Kind == OperandKind::AddressRegister;
		bool secondAddress = second.Kind == OperandKind::AddressRegister;
		if (!(firstData || firstAddress) || !(secondData || secondAddress))
		{
			Error("exg needs two registers");
			return;
		}
		m_WordCount = 1;
		// The first operand goes in bits 9-11, as Motorola documents (SNASM68K orders the pair differently).
		if (firstData && secondData)
			m_Words[0] = static_cast<uint16_t>(0xC140 | (first.Register << 9) | second.Register);
		else if (firstAddress && secondAddress)
			m_Words[0] = static_cast<uint16_t>(0xC148 | (first.Register << 9) | second.Register);
		else if (firstData)
			m_Words[0] = static_cast<uint16_t>(0xC188 | (first.Register << 9) | second.Register);
		else
			m_Words[0] = static_cast<uint16_t>(0xC188 | (second.Register << 9) | first.Register);
	}

	void M68000Encoder::EncodeRegisterOnly(Family family, uint16_t base, char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		switch (family)
		{
			case Family::Simple:
				if (!RequireOperands(0) || !ResolveSize(size, "", 'w', resolved))
					return;
				m_WordCount = 1;
				m_Words[0] = base;
				return;
			case Family::Ext:
				if (!RequireOperands(1) || !ResolveSize(size, "wl", 'w', resolved) || !RequireKind(m_Operand[0], OperandKind::DataRegister, "a data register"))
					return;
				m_WordCount = 1;
				m_Words[0] = static_cast<uint16_t>((resolved == 'l' ? 0x48C0 : 0x4880) | m_Operand[0].Register);
				return;
			case Family::Swap:
				if (!RequireOperands(1) || !ResolveSize(size, "w", 'w', resolved) || !RequireKind(m_Operand[0], OperandKind::DataRegister, "a data register"))
					return;
				m_WordCount = 1;
				m_Words[0] = static_cast<uint16_t>(base | m_Operand[0].Register);
				return;
			default:
				if (!RequireOperands(1) || !ResolveSize(size, "", 'w', resolved) || !RequireKind(m_Operand[0], OperandKind::AddressRegister, "an address register"))
					return;
				m_WordCount = 1;
				m_Words[0] = static_cast<uint16_t>(base | m_Operand[0].Register);
				return;
		}
	}

	void M68000Encoder::EncodeLink(char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(2) || !ResolveSize(size, "w", 'w', resolved) || !RequireKind(m_Operand[0], OperandKind::AddressRegister, "an address register")
			|| !RequireKind(m_Operand[1], OperandKind::Immediate, "an immediate value"))
			return;
		m_WordCount = 1;
		const ExpressionValue& value = m_Operand[1].Value;
		if (value.Value < -0x8000 || value.Value > 0x7FFF)
			ValueError(value, std::format("link: displacement {} does not fit in 16 bits", value.Value));
		m_Words[0] = static_cast<uint16_t>(0x4E50 | m_Operand[0].Register);
		AppendWord(static_cast<uint16_t>(value.Value));
	}

	void M68000Encoder::EncodeStop(char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(1) || !ResolveSize(size, "", 'w', resolved) || !RequireKind(m_Operand[0], OperandKind::Immediate, "an immediate value"))
			return;
		m_WordCount = 1;
		m_Words[0] = 0x4E72;
		AppendImmediate(m_Operand[0].Value, 2);
	}

	void M68000Encoder::EncodeTrap(char size)
	{
		m_WordCount = 0;
		char resolved = 'w';
		if (!RequireOperands(1) || !ResolveSize(size, "", 'w', resolved) || !RequireKind(m_Operand[0], OperandKind::Immediate, "an immediate value"))
			return;
		m_WordCount = 1;
		const ExpressionValue& value = m_Operand[0].Value;
		if (value.Value < 0 || value.Value > 15)
			ValueError(value, std::format("trap: vector {} is not in the range 0-15", value.Value));
		m_Words[0] = static_cast<uint16_t>(0x4E40 | (value.Value & 15));
	}

}
