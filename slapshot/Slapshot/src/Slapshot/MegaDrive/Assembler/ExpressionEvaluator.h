#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace Slapshot::MegaDrive {

	struct ExpressionValue
	{
		int64_t Value = 0;
		// True when every symbol in the expression was defined earlier in the current pass. Encoders only
		// let Known values pick a shorter encoding, which keeps instruction sizes identical in every pass.
		bool Known = true;
	};

	// What the evaluator needs from the assembler that owns the symbols.
	class ExpressionContext
	{
	public:
		virtual ~ExpressionContext() = default;

		// Returns false when the symbol has no value yet (the implementation records the forward reference).
		// known is set when the symbol was defined earlier in the current pass.
		virtual bool ResolveSymbol(std::string_view name, int64_t& value, bool& known) = 0;
		// True when the symbol has been defined earlier in the current pass (def(), ifd).
		virtual bool IsSymbolDefined(std::string_view name) = 0;
		virtual int64_t LocationCounter() const = 0;
		virtual int64_t ComparisonTrueValue() const = 0;
		virtual void ReportExpressionError(const std::string& message) = 0;
	};

	// Recursive-descent evaluator for assembler expressions on 64-bit signed integers.
	//
	// Numbers: decimal, $hex, 0xhex, hexh (leading digit), %binary, binaryb, @octal, 'AB' / "AB" character
	// constants (big-endian, up to 4 characters). "*" (and "$" on its own) is the location counter.
	// Operators, loosest first (C precedence): || , && , | ! , ^ , & , = == <> != , < > <= >= , << >> , + - ,
	// * / % , then unary - + ~ !. Comparisons give ComparisonTrueValue() or 0.
	// Functions: def(symbol), strlen("text").
	class ExpressionEvaluator
	{
	public:
		explicit ExpressionEvaluator(ExpressionContext& context);

		// Evaluates the whole of text. Returns false after reporting a syntax error through the context.
		// A reference to a symbol that has no value yet is not an error here: the result is 0 with Known false.
		[[nodiscard]] bool Evaluate(std::string_view text, ExpressionValue& result);

	private:
		bool ParseBinary(int minimumPrecedence, ExpressionValue& result);
		bool ParseUnary(ExpressionValue& result);
		bool ParsePrimary(ExpressionValue& result);
		bool ParseNumber(ExpressionValue& result);
		bool ParseCharacterConstant(ExpressionValue& result);
		bool ParseIdentifier(ExpressionValue& result);
		bool ParseRadix(size_t start, size_t end, int radix, ExpressionValue& result);
		void SkipSpaces();
		char Peek(size_t offset = 0) const;
		bool Fail(const std::string& message);

	private:
		ExpressionContext& m_Context;
		std::string_view m_Text;
		size_t m_Position = 0;
		uint32_t m_Depth = 0;
	};

}
