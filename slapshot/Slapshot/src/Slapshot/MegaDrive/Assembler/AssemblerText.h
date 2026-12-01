#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Character and line helpers shared by the assembler front end, the expression evaluator and the
// CPU encoders. Assembly source is treated as bytes: no locale, no Unicode classification.
namespace Slapshot::MegaDrive::AssemblerText {

	constexpr bool IsSpace(char c) { return c == ' ' || c == '\t'; }
	constexpr bool IsDigit(char c) { return c >= '0' && c <= '9'; }
	constexpr bool IsAlpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
	constexpr bool IsAlphaNumeric(char c) { return IsAlpha(c) || IsDigit(c); }
	constexpr bool IsHexDigit(char c) { return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
	constexpr bool IsIdentifierStart(char c) { return IsAlpha(c) || c == '_' || c == '.' || c == '@'; }
	constexpr bool IsIdentifierChar(char c) { return IsAlphaNumeric(c) || c == '_' || c == '.' || c == '@' || c == '?'; }
	constexpr char ToLower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

	constexpr int HexValue(char c)
	{
		if (IsDigit(c))
			return c - '0';
		return ToLower(c) - 'a' + 10;
	}

	inline std::string ToLower(std::string_view text)
	{
		std::string result(text);
		for (char& c : result)
			c = ToLower(c);
		return result;
	}

	inline bool EqualsIgnoreCase(std::string_view a, std::string_view b)
	{
		if (a.size() != b.size())
			return false;
		for (size_t i = 0; i < a.size(); i++)
		{
			if (ToLower(a[i]) != ToLower(b[i]))
				return false;
		}
		return true;
	}

	inline std::string_view Trim(std::string_view text)
	{
		size_t begin = 0;
		size_t end = text.size();
		while (begin < end && IsSpace(text[begin]))
			begin++;
		while (end > begin && IsSpace(text[end - 1]))
			end--;
		return text.substr(begin, end - begin);
	}

	// A quote character opens a string unless it directly follows a letter or digit; that case is the
	// Z80 register AF' and never a string.
	constexpr bool OpensString(std::string_view text, size_t index)
	{
		char c = text[index];
		if (c != '\'' && c != '"')
			return false;
		return index == 0 || !IsAlphaNumeric(text[index - 1]);
	}

	// Index of the ';' that starts a comment, or text.size() when there is none.
	size_t FindCommentStart(std::string_view text);

	// Splits an operand field at top-level commas (outside strings and parentheses).
	// With stopAtWhitespace the field ends at the first blank that is not next to an operator or a comma,
	// so "move.w d0,d1  old style comment" works the way it does in asm68k and vasm.
	void SplitOperands(std::string_view field, bool stopAtWhitespace, std::vector<std::string_view>& operands);

	// Splits macro arguments: commas outside strings, parentheses and <angle brackets> separate arguments,
	// and an argument wrapped in <> loses the brackets.
	void SplitMacroArguments(std::string_view field, std::vector<std::string>& arguments);

	// When text is one complete string literal ('..' or ".."), stores its characters (a doubled quote
	// stands for one quote character) and returns true.
	bool ParseStringLiteral(std::string_view text, std::string& characters);

	// True when the first '(' of text is closed by its last character.
	bool IsWrappedInParentheses(std::string_view text);

}
