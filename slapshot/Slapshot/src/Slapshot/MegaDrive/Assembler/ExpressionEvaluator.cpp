#include "Slapshot/MegaDrive/Assembler/ExpressionEvaluator.h"

#include "Slapshot/MegaDrive/Assembler/AssemblerText.h"

#include <format>
#include <limits>

namespace Slapshot::MegaDrive {

	using namespace AssemblerText;

	namespace {

		// Deeply nested parentheses would otherwise overflow the native stack.
		constexpr uint32_t c_MaxExpressionDepth = 200;

		enum class BinaryOperator : uint8_t
		{
			None, Multiply, Divide, Modulo, Add, Subtract, ShiftLeft, ShiftRight,
			Less, Greater, LessEqual, GreaterEqual, Equal, NotEqual,
			BitAnd, BitXor, BitOr, LogicalAnd, LogicalOr
		};

		struct OperatorToken
		{
			BinaryOperator Operator = BinaryOperator::None;
			int Precedence = 0;
			size_t Length = 0;
		};

		OperatorToken ReadOperator(std::string_view text, size_t position)
		{
			char c = position < text.size() ? text[position] : '\0';
			char next = position + 1 < text.size() ? text[position + 1] : '\0';
			switch (c)
			{
				case '*': return { BinaryOperator::Multiply, 10, 1 };
				case '/': return { BinaryOperator::Divide, 10, 1 };
				case '%': return { BinaryOperator::Modulo, 10, 1 };
				case '+': return { BinaryOperator::Add, 9, 1 };
				case '-': return { BinaryOperator::Subtract, 9, 1 };
				case '<':
					if (next == '<')
						return { BinaryOperator::ShiftLeft, 8, 2 };
					if (next == '=')
						return { BinaryOperator::LessEqual, 7, 2 };
					if (next == '>')
						return { BinaryOperator::NotEqual, 6, 2 };
					return { BinaryOperator::Less, 7, 1 };
				case '>':
					if (next == '>')
						return { BinaryOperator::ShiftRight, 8, 2 };
					if (next == '=')
						return { BinaryOperator::GreaterEqual, 7, 2 };
					return { BinaryOperator::Greater, 7, 1 };
				case '=':
					return { BinaryOperator::Equal, 6, static_cast<size_t>(next == '=' ? 2 : 1) };
				case '!':
					if (next == '=')
						return { BinaryOperator::NotEqual, 6, 2 };
					// asm68k writes bitwise OR as '!' as well as '|'.
					return { BinaryOperator::BitOr, 3, 1 };
				case '&':
					if (next == '&')
						return { BinaryOperator::LogicalAnd, 2, 2 };
					return { BinaryOperator::BitAnd, 5, 1 };
				case '^': return { BinaryOperator::BitXor, 4, 1 };
				case '|':
					if (next == '|')
						return { BinaryOperator::LogicalOr, 1, 2 };
					return { BinaryOperator::BitOr, 3, 1 };
				default:
					return {};
			}
		}

		// Two's-complement wrap-around without signed-overflow undefined behaviour.
		int64_t WrapAdd(int64_t a, int64_t b) { return static_cast<int64_t>(static_cast<uint64_t>(a) + static_cast<uint64_t>(b)); }
		int64_t WrapSubtract(int64_t a, int64_t b) { return static_cast<int64_t>(static_cast<uint64_t>(a) - static_cast<uint64_t>(b)); }
		int64_t WrapMultiply(int64_t a, int64_t b) { return static_cast<int64_t>(static_cast<uint64_t>(a) * static_cast<uint64_t>(b)); }

	}

	ExpressionEvaluator::ExpressionEvaluator(ExpressionContext& context)
		: m_Context(context)
	{
	}

	bool ExpressionEvaluator::Evaluate(std::string_view text, ExpressionValue& result)
	{
		m_Text = text;
		m_Position = 0;
		m_Depth = 0;
		result = {};

		SkipSpaces();
		if (m_Position == m_Text.size())
			return Fail("expression expected");
		if (!ParseBinary(1, result))
			return false;
		SkipSpaces();
		if (m_Position != m_Text.size())
			return Fail(std::format("unexpected '{}' in expression '{}'", m_Text.substr(m_Position, 1), m_Text));
		return true;
	}

	bool ExpressionEvaluator::ParseBinary(int minimumPrecedence, ExpressionValue& result)
	{
		if (++m_Depth > c_MaxExpressionDepth)
			return Fail("expression is nested too deeply");
		if (!ParseUnary(result))
			return false;

		while (true)
		{
			SkipSpaces();
			OperatorToken token = ReadOperator(m_Text, m_Position);
			if (token.Operator == BinaryOperator::None || token.Precedence < minimumPrecedence)
				break;
			m_Position += token.Length;

			ExpressionValue right;
			if (!ParseBinary(token.Precedence + 1, right))
				return false;

			bool known = result.Known && right.Known;
			int64_t a = result.Value;
			int64_t b = right.Value;
			int64_t trueValue = m_Context.ComparisonTrueValue();
			int64_t value = 0;
			switch (token.Operator)
			{
				case BinaryOperator::Multiply: value = WrapMultiply(a, b); break;
				case BinaryOperator::Divide:
				case BinaryOperator::Modulo:
					if (b == 0)
					{
						// A forward reference is still 0 in the first pass; only a real zero is an error.
						if (right.Known)
							return Fail("division by zero");
						value = 0;
					}
					else if (b == -1)
						value = token.Operator == BinaryOperator::Divide ? WrapSubtract(0, a) : 0;
					else
						value = token.Operator == BinaryOperator::Divide ? a / b : a % b;
					break;
				case BinaryOperator::Add: value = WrapAdd(a, b); break;
				case BinaryOperator::Subtract: value = WrapSubtract(a, b); break;
				case BinaryOperator::ShiftLeft:
					value = (b < 0 || b > 63) ? 0 : static_cast<int64_t>(static_cast<uint64_t>(a) << b);
					break;
				case BinaryOperator::ShiftRight:
					// Arithmetic shift (C++20 defines >> on negative values that way), as vasm does.
					value = (b < 0 || b > 63) ? (a < 0 ? -1 : 0) : (a >> b);
					break;
				case BinaryOperator::Less: value = a < b ? trueValue : 0; break;
				case BinaryOperator::Greater: value = a > b ? trueValue : 0; break;
				case BinaryOperator::LessEqual: value = a <= b ? trueValue : 0; break;
				case BinaryOperator::GreaterEqual: value = a >= b ? trueValue : 0; break;
				case BinaryOperator::Equal: value = a == b ? trueValue : 0; break;
				case BinaryOperator::NotEqual: value = a != b ? trueValue : 0; break;
				case BinaryOperator::BitAnd: value = a & b; break;
				case BinaryOperator::BitXor: value = a ^ b; break;
				case BinaryOperator::BitOr: value = a | b; break;
				case BinaryOperator::LogicalAnd: value = (a != 0 && b != 0) ? trueValue : 0; break;
				case BinaryOperator::LogicalOr: value = (a != 0 || b != 0) ? trueValue : 0; break;
				case BinaryOperator::None: break;
			}
			result.Value = value;
			result.Known = known;
		}

		m_Depth--;
		return true;
	}

	bool ExpressionEvaluator::ParseUnary(ExpressionValue& result)
	{
		SkipSpaces();
		char c = Peek();
		if (c == '-' || c == '+' || c == '~' || c == '!')
		{
			if (++m_Depth > c_MaxExpressionDepth)
				return Fail("expression is nested too deeply");
			m_Position++;
			if (!ParseUnary(result))
				return false;
			m_Depth--;
			if (c == '-')
				result.Value = WrapSubtract(0, result.Value);
			else if (c == '~')
				result.Value = ~result.Value;
			else if (c == '!')
				result.Value = result.Value == 0 ? m_Context.ComparisonTrueValue() : 0;
			return true;
		}
		return ParsePrimary(result);
	}

	bool ExpressionEvaluator::ParsePrimary(ExpressionValue& result)
	{
		SkipSpaces();
		char c = Peek();
		if (c == '\0')
			return Fail(std::format("expression '{}' is incomplete", m_Text));

		if (c == '(')
		{
			m_Position++;
			if (!ParseBinary(1, result))
				return false;
			SkipSpaces();
			if (Peek() != ')')
				return Fail(std::format("missing ')' in expression '{}'", m_Text));
			m_Position++;
			return true;
		}
		if (c == '*')
		{
			m_Position++;
			result.Value = m_Context.LocationCounter();
			return true;
		}
		if (c == '$')
		{
			if (IsHexDigit(Peek(1)))
			{
				size_t start = ++m_Position;
				while (IsHexDigit(Peek()))
					m_Position++;
				return ParseRadix(start, m_Position, 16, result);
			}
			m_Position++;
			result.Value = m_Context.LocationCounter();
			return true;
		}
		if (c == '%')
		{
			if (Peek(1) != '0' && Peek(1) != '1')
				return Fail("binary digits expected after '%'");
			size_t start = ++m_Position;
			while (Peek() == '0' || Peek() == '1')
				m_Position++;
			return ParseRadix(start, m_Position, 2, result);
		}
		if (c == '@')
		{
			// "@17" is octal; "@loop" and "@1a" are local labels.
			size_t end = m_Position + 1;
			while (end < m_Text.size() && m_Text[end] >= '0' && m_Text[end] <= '7')
				end++;
			if (end > m_Position + 1 && (end == m_Text.size() || !IsIdentifierChar(m_Text[end])))
			{
				size_t start = m_Position + 1;
				m_Position = end;
				return ParseRadix(start, end, 8, result);
			}
			return ParseIdentifier(result);
		}
		if (IsDigit(c))
			return ParseNumber(result);
		if (c == '\'' || c == '"')
			return ParseCharacterConstant(result);
		if (IsIdentifierStart(c))
			return ParseIdentifier(result);

		return Fail(std::format("unexpected '{}' in expression '{}'", std::string_view(&m_Text[m_Position], 1), m_Text));
	}

	bool ExpressionEvaluator::ParseNumber(ExpressionValue& result)
	{
		size_t start = m_Position;
		if (Peek() == '0' && (Peek(1) == 'x' || Peek(1) == 'X') && IsHexDigit(Peek(2)))
		{
			m_Position += 2;
			size_t digits = m_Position;
			while (IsHexDigit(Peek()))
				m_Position++;
			return ParseRadix(digits, m_Position, 16, result);
		}

		size_t end = start;
		while (end < m_Text.size() && IsAlphaNumeric(m_Text[end]))
			end++;
		m_Position = end;
		std::string_view token = m_Text.substr(start, end - start);

		auto all = [](std::string_view digits, int radix)
		{
			if (digits.empty())
				return false;
			for (char c : digits)
			{
				if (!IsHexDigit(c) || HexValue(c) >= radix)
					return false;
			}
			return true;
		};

		if (all(token, 10))
			return ParseRadix(start, end, 10, result);
		char suffix = ToLower(token.back());
		std::string_view body = token.substr(0, token.size() - 1);
		if (suffix == 'h' && all(body, 16))
			return ParseRadix(start, end - 1, 16, result);
		if (suffix == 'b' && all(body, 2))
			return ParseRadix(start, end - 1, 2, result);
		if ((suffix == 'o' || suffix == 'q') && all(body, 8))
			return ParseRadix(start, end - 1, 8, result);
		return Fail(std::format("invalid number '{}'", token));
	}

	bool ExpressionEvaluator::ParseRadix(size_t start, size_t end, int radix, ExpressionValue& result)
	{
		uint64_t value = 0;
		for (size_t index = start; index < end; index++)
		{
			uint64_t digit = static_cast<uint64_t>(HexValue(m_Text[index]));
			if (value > (std::numeric_limits<uint64_t>::max() - digit) / static_cast<uint64_t>(radix))
				return Fail(std::format("number '{}' is too large", m_Text.substr(start, end - start)));
			value = value * static_cast<uint64_t>(radix) + digit;
		}
		result.Value = static_cast<int64_t>(value);
		result.Known = true;
		return true;
	}

	bool ExpressionEvaluator::ParseCharacterConstant(ExpressionValue& result)
	{
		char quote = m_Text[m_Position];
		size_t index = m_Position + 1;
		uint64_t value = 0;
		uint32_t count = 0;
		while (true)
		{
			if (index >= m_Text.size())
				return Fail(std::format("unterminated character constant in '{}'", m_Text));
			char c = m_Text[index++];
			if (c == quote)
			{
				if (index < m_Text.size() && m_Text[index] == quote)
					index++;
				else
					break;
			}
			if (++count > 4)
				return Fail("character constant is longer than 4 characters");
			value = (value << 8) | static_cast<uint8_t>(c);
		}
		m_Position = index;
		result.Value = static_cast<int64_t>(value);
		result.Known = true;
		return true;
	}

	bool ExpressionEvaluator::ParseIdentifier(ExpressionValue& result)
	{
		size_t start = m_Position++;
		while (IsIdentifierChar(Peek()))
			m_Position++;
		std::string_view name = m_Text.substr(start, m_Position - start);

		size_t afterName = m_Position;
		SkipSpaces();
		if (Peek() == '(' && (EqualsIgnoreCase(name, "def") || EqualsIgnoreCase(name, "strlen")))
		{
			size_t open = m_Position;
			size_t close = m_Text.find(')', open);
			if (EqualsIgnoreCase(name, "strlen"))
			{
				// The argument is a string, which may itself contain ')'.
				std::string_view rest = Trim(m_Text.substr(open + 1));
				if (!rest.empty() && (rest.front() == '\'' || rest.front() == '"'))
				{
					size_t quoteStart = static_cast<size_t>(rest.data() - m_Text.data());
					size_t quoteEnd = m_Text.find(rest.front(), quoteStart + 1);
					close = quoteEnd == std::string_view::npos ? quoteEnd : m_Text.find(')', quoteEnd);
				}
			}
			if (close == std::string_view::npos)
				return Fail(std::format("missing ')' after {}(", name));
			std::string_view argument = Trim(m_Text.substr(open + 1, close - open - 1));
			m_Position = close + 1;
			if (EqualsIgnoreCase(name, "def"))
				result.Value = m_Context.IsSymbolDefined(argument) ? m_Context.ComparisonTrueValue() : 0;
			else
			{
				std::string characters;
				if (ParseStringLiteral(argument, characters))
					result.Value = static_cast<int64_t>(characters.size());
				else
					result.Value = static_cast<int64_t>(argument.size());
			}
			result.Known = true;
			return true;
		}
		m_Position = afterName;

		int64_t value = 0;
		bool known = false;
		if (m_Context.ResolveSymbol(name, value, known))
		{
			result.Value = value;
			result.Known = known;
		}
		else
		{
			result.Value = 0;
			result.Known = false;
		}
		return true;
	}

	void ExpressionEvaluator::SkipSpaces()
	{
		while (m_Position < m_Text.size() && IsSpace(m_Text[m_Position]))
			m_Position++;
	}

	char ExpressionEvaluator::Peek(size_t offset) const
	{
		return m_Position + offset < m_Text.size() ? m_Text[m_Position + offset] : '\0';
	}

	bool ExpressionEvaluator::Fail(const std::string& message)
	{
		m_Context.ReportExpressionError(message);
		return false;
	}

}
