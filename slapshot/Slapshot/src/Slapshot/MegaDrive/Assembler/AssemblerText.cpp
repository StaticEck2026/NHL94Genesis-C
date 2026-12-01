#include "Slapshot/MegaDrive/Assembler/AssemblerText.h"

namespace Slapshot::MegaDrive::AssemblerText {

	namespace {

		bool IsOperatorBeforeBlank(char c)
		{
			switch (c)
			{
				case ',': case '+': case '-': case '*': case '/': case '&': case '|': case '^': case '<':
				case '>': case '=': case '~': case '!': case '(': case '#': case '%':
					return true;
				default:
					return false;
			}
		}

		// '*' is left out on purpose: "move.w d0,d1 * comment" is an old Motorola comment style.
		bool IsOperatorAfterBlank(char c)
		{
			switch (c)
			{
				case ',': case '+': case '-': case '/': case '&': case '|': case '^': case '<':
				case '>': case '=': case '!': case ')': case '%':
					return true;
				default:
					return false;
			}
		}

	}

	size_t FindCommentStart(std::string_view text)
	{
		char quote = 0;
		for (size_t i = 0; i < text.size(); i++)
		{
			char c = text[i];
			if (quote != 0)
			{
				if (c == quote)
					quote = 0;
			}
			else if (OpensString(text, i))
				quote = c;
			else if (c == ';')
				return i;
		}
		return text.size();
	}

	void SplitOperands(std::string_view field, bool stopAtWhitespace, std::vector<std::string_view>& operands)
	{
		operands.clear();
		size_t size = field.size();
		size_t index = 0;
		while (index < size && IsSpace(field[index]))
			index++;
		if (index == size)
			return;

		size_t start = index;
		uint32_t depth = 0;
		char quote = 0;
		for (; index < size; index++)
		{
			char c = field[index];
			if (quote != 0)
			{
				if (c == quote)
					quote = 0;
				continue;
			}
			if (OpensString(field, index))
			{
				quote = c;
				continue;
			}
			if (c == '(')
				depth++;
			else if (c == ')')
			{
				if (depth > 0)
					depth--;
			}
			else if (c == ',' && depth == 0)
			{
				operands.push_back(Trim(field.substr(start, index - start)));
				start = index + 1;
			}
			else if (IsSpace(c) && depth == 0 && stopAtWhitespace)
			{
				size_t next = index;
				while (next < size && IsSpace(field[next]))
					next++;
				if (next == size)
					break;
				std::string_view before = Trim(field.substr(start, index - start));
				bool continues = before.empty() || IsOperatorBeforeBlank(before.back()) || IsOperatorAfterBlank(field[next]);
				if (!continues)
					break;
				index = next - 1;
			}
		}
		operands.push_back(Trim(field.substr(start, index - start)));
	}

	void SplitMacroArguments(std::string_view field, std::vector<std::string>& arguments)
	{
		arguments.clear();
		field = Trim(field);
		if (field.empty())
			return;

		size_t size = field.size();
		size_t start = 0;
		uint32_t depth = 0;
		uint32_t angleDepth = 0;
		char quote = 0;
		auto push = [&](size_t end)
		{
			std::string_view argument = Trim(field.substr(start, end - start));
			if (argument.size() >= 2 && argument.front() == '<' && argument.back() == '>')
				argument = argument.substr(1, argument.size() - 2);
			arguments.emplace_back(argument);
		};
		for (size_t index = 0; index < size; index++)
		{
			char c = field[index];
			if (quote != 0)
			{
				if (c == quote)
					quote = 0;
				continue;
			}
			if (OpensString(field, index))
				quote = c;
			else if (c == '<' && Trim(field.substr(start, index - start)).empty())
				angleDepth = 1;
			else if (c == '>' && angleDepth > 0)
				angleDepth = 0;
			else if (angleDepth > 0)
				continue;
			else if (c == '(')
				depth++;
			else if (c == ')')
			{
				if (depth > 0)
					depth--;
			}
			else if (c == ',' && depth == 0)
			{
				push(index);
				start = index + 1;
			}
		}
		push(size);
	}

	bool ParseStringLiteral(std::string_view text, std::string& characters)
	{
		if (text.size() < 2)
			return false;
		char quote = text.front();
		if ((quote != '\'' && quote != '"') || text.back() != quote)
			return false;

		characters.clear();
		size_t last = text.size() - 1;
		for (size_t index = 1; index < last; index++)
		{
			char c = text[index];
			if (c == quote)
			{
				// A quote inside the literal must be doubled; a single one means the text is something
				// like 'a'+'b', which is an expression and not one string.
				if (index + 1 < last && text[index + 1] == quote)
					index++;
				else
					return false;
			}
			characters.push_back(c);
		}
		return true;
	}

	bool IsWrappedInParentheses(std::string_view text)
	{
		if (text.size() < 2 || text.front() != '(' || text.back() != ')')
			return false;
		uint32_t depth = 0;
		char quote = 0;
		for (size_t index = 0; index < text.size(); index++)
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
				depth++;
			else if (c == ')')
			{
				if (depth == 0)
					return false;
				depth--;
				if (depth == 0 && index + 1 != text.size())
					return false;
			}
		}
		return depth == 0;
	}

}
