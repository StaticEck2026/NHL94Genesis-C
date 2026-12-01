#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/MegaDrive/Assembler/AssemblerTypes.h"
#include "Slapshot/MegaDrive/Assembler/ExpressionEvaluator.h"
#include "Slapshot/MegaDrive/Assembler/SymbolTable.h"

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Slapshot::MegaDrive {

	// What differs between the CPUs at the level of the shared front end.
	struct AssemblerCpuTraits
	{
		// Byte order of dc.w / dc.l / dw.
		bool BigEndian = true;
		// Instructions must start on an even address (68000).
		bool AlignedInstructions = true;
		// A mnemonic may start in column 1 (Z80 sources are often written that way).
		bool InstructionsInColumnOne = false;
		// ".org", ".db" and friends are accepted as well as "org", "db" (asm80 style).
		bool DotDirectives = false;
		// Size of ds / dc / rs without a suffix.
		uint8_t DefaultDataSize = 2;
	};

	// The CPU-independent part of the assemblers: source and include handling, labels and symbols, macros,
	// repeats, conditionals, data directives, the output image and the pass loop. A CPU encoder derives from
	// it and supplies instruction encoding.
	//
	// The source is assembled in full once per pass. A reference to a symbol defined later uses the value
	// the symbol had at the end of the previous pass, and passes repeat until no symbol moves. Every
	// encoding-size decision uses only values that are Known (defined earlier in the same pass), so the
	// layout of a pass never depends on a guess and normally two passes are enough.
	class AssemblerCore : public ExpressionContext
	{
	public:
		AssemblerCore(const AssemblerOptions& options, const AssemblerCpuTraits& traits);
		~AssemblerCore() override = default;

		[[nodiscard]] AssemblyResult AssembleFile(const std::filesystem::path& path);
		[[nodiscard]] AssemblyResult AssembleSource(std::string_view source, std::string_view sourceName);

	protected:
		// Settings that "opt" can change while assembling; they start from AssemblerOptions in every pass.
		struct Settings
		{
			bool OptimizeAbsoluteShort = true;
			bool OptimizeBackwardBranches = true;
			bool OptimizeZeroDisplacement = false;
			bool OptimizeMoveQuick = false;
			bool OptimizeAddQuick = false;
			bool OptimizeSubQuick = false;
			bool AutoEven = false;
			bool EnableWarnings = true;
		};

		// --- CPU hooks ---------------------------------------------------------------------------------
		// mnemonic is lower case and has no size suffix.
		virtual bool IsInstruction(std::string_view mnemonic) const = 0;
		// size is 0 or one of 'b', 'w', 'l', 's'. The encoder reports problems with Error() and emits bytes
		// with the Emit functions; it must emit the same number of bytes whether or not it reported an error.
		virtual void AssembleInstruction(std::string_view mnemonic, char size, std::string_view operandField) = 0;
		// equr: parses a register name into the value stored in the symbol table.
		virtual bool ParseRegisterAlias(std::string_view text, int64_t& value);
		// reg: parses a MOVEM register list into its mask.
		virtual bool ParseRegisterListAlias(std::string_view text, int64_t& value);

		// --- Services for encoders ----------------------------------------------------------------------
		[[nodiscard]] bool EvaluateExpression(std::string_view text, ExpressionValue& result);
		void Error(std::string message);
		void Warning(std::string message);
		void Note(std::string message);
		// Reports an error that depends on an operand value. In the first pass a value that involves a forward
		// reference is not final, so the error is dropped; a later pass reports it if it is real.
		void ValueError(const ExpressionValue& value, std::string message);
		void ValueWarning(const ExpressionValue& value, std::string message);

		// Run-time address of the next byte (differs from the output position inside obj/objend).
		int64_t ProgramCounter() const { return m_Location + m_ObjOffset; }
		void EmitByte(uint8_t value);
		void EmitValue(int64_t value, uint32_t size);
		// A symbol defined earlier in the current pass, or nullptr.
		const SymbolEntry* FindDefinedSymbol(std::string_view name) const;

		const Settings& CurrentSettings() const { return m_Settings; }
		const AssemblerOptions& Options() const { return m_Options; }
		uint32_t Pass() const { return m_Pass; }

		// --- ExpressionContext ---------------------------------------------------------------------------
		bool ResolveSymbol(std::string_view name, int64_t& value, bool& known) override;
		bool IsSymbolDefined(std::string_view name) override;
		// "*" (and "$" for the Z80) is the address of the statement it is used in, so "dc.w *,*" stores the same
		// address twice and "jr $" jumps to itself.
		int64_t LocationCounter() const override { return m_StatementCounter; }
		int64_t ComparisonTrueValue() const override { return m_Options.ComparisonTrueValue; }
		void ReportExpressionError(const std::string& message) override;

	private:
		enum class Directive : uint8_t;
		struct DirectiveInfo
		{
			Directive Id;
			uint8_t ForcedSize;
		};

		struct SourceLine
		{
			std::string Text;
			uint32_t FileIndex = 0;
			uint32_t Line = 0;
		};
		using SourceLines = std::vector<SourceLine>;

		struct Macro
		{
			std::string Name;
			std::vector<std::string> Parameters;
			Ref<SourceLines> Body;
		};

		enum class FrameKind : uint8_t
		{
			File, Macro, Repeat, While
		};

		struct Frame
		{
			FrameKind Kind = FrameKind::File;
			Ref<const SourceLines> Lines;
			size_t Index = 0;
			size_t ConditionalDepth = 0;
			// Macro frames
			Ref<const Macro> Definition;
			std::vector<std::string> Arguments;
			std::string SizeArgument;
			uint32_t UniqueId = 0;
			uint32_t InvokeFile = 0;
			uint32_t InvokeLine = 0;
			// Repeat frames: iterations still to run after the current one. While frames: the condition.
			uint64_t Remaining = 0;
			std::string Condition;
			// File frames
			std::string Directory;
		};

		struct Conditional
		{
			bool ParentActive = true;
			bool Active = true;
			bool Taken = false;
			bool SeenElse = false;
			uint32_t FileIndex = 0;
			uint32_t Line = 0;
		};

		struct Statement
		{
			std::string_view Label;
			std::string_view Mnemonic;
			std::string Base;
			char Size = 0;
			std::string_view OperandField;
		};

		struct ForwardReference
		{
			std::string Key;
			std::string Name;
			uint32_t FileIndex = 0;
			uint32_t Line = 0;
		};

		struct TokenClass
		{
			std::string Base;
			char Size = 0;
			const DirectiveInfo* DirectiveEntry = nullptr;
			bool IsMacro = false;
			bool IsInstruction = false;
		};

		struct LoadedFile
		{
			std::string Name;
			Ref<const std::vector<uint8_t>> Data;
		};

	private:
		AssemblyResult Run(Ref<const SourceLines> rootLines, const std::string& rootDirectory);
		void BeginPass(uint32_t pass, const Ref<const SourceLines>& rootLines, const std::string& rootDirectory);
		void RunPass();
		void EndPass();
		void EndFrame();
		AssemblyResult BuildResult();

		// Statements
		void ProcessLine(std::string_view line);
		bool ParseStatement(std::string_view line, Statement& statement);
		TokenClass ClassifyToken(std::string_view token) const;
		const DirectiveInfo* FindDirective(std::string_view lowerName) const;
		bool IsLabelDirective(std::string_view token) const;
		void ProcessInactiveStatement(const Statement& statement);
		void ExecuteDirective(const DirectiveInfo& info, const Statement& statement);

		// Symbols
		std::string MakeSymbolKey(std::string_view name) const;
		std::string DisplayName(std::string_view name) const;
		bool IsValidSymbolName(std::string_view name) const;
		void DefineLabel(std::string_view name);
		void DefineSymbol(std::string_view name, int64_t value, SymbolKind kind);
		void DefineStatementLabel(const Statement& statement);

		// Directives
		void DirectiveEquate(const Statement& statement, SymbolKind kind);
		void DirectiveRegisterAlias(const Statement& statement, bool list);
		void DirectiveData(const Statement& statement, uint32_t size);
		void DirectiveDataBlock(const Statement& statement, uint32_t size);
		void DirectiveSpace(const Statement& statement, uint32_t size);
		void DirectiveReserve(const Statement& statement, uint32_t size);
		void DirectiveAlign(const Statement& statement);
		void DirectiveCnop(const Statement& statement);
		void DirectiveInclude(const Statement& statement);
		void DirectiveIncludeBinary(const Statement& statement);
		void DirectiveMacro(const Statement& statement);
		void DirectiveRepeat(const Statement& statement);
		void DirectiveWhile(const Statement& statement);
		void DirectiveIf(const DirectiveInfo& info, const Statement& statement, bool parentActive);
		void DirectiveElse(const Statement& statement, bool isElseIf);
		void DirectiveEndIf();
		void DirectiveOpt(const Statement& statement);
		void DirectiveInform(const Statement& statement);
		void DirectiveMessage(const Statement& statement, DiagnosticSeverity severity);
		bool EvaluateCondition(const DirectiveInfo& info, const Statement& statement);
		bool EvaluateOperand(std::string_view text, int64_t& value);
		bool EvaluateSingleOperand(const Statement& statement, const char* what, int64_t& value);

		// Macros and blocks
		void InvokeMacro(const Ref<const Macro>& macro, const Statement& statement);
		bool SubstituteMacroArguments(const std::string& text, const Frame& frame, std::string& output);
		bool CollectBlock(Directive open, Directive close, SourceLines& lines);
		Frame* NearestMacroFrame();
		void ExitMacro();
		bool IsActive() const { return m_Conditionals.empty() || m_Conditionals.back().Active; }

		// Files
		bool LoadFile(std::string_view writtenPath, LoadedFile& file);
		std::optional<std::vector<uint8_t>> ReadFileBytes(const std::filesystem::path& path) const;
		uint32_t InternFileName(const std::string& name);
		Ref<SourceLines> SplitLines(std::string_view text, uint32_t fileIndex) const;
		std::string CurrentDirectory() const;

		// Output
		void WriteImage(int64_t address, uint8_t value);
		void EmitFill(int64_t count, uint8_t value);
		void AlignTo(int64_t multiple, int64_t offset);
		void AutoEven();
		void FlushSourceMap();

		// Diagnostics
		void Report(DiagnosticSeverity severity, std::string message);
		void ReportAt(DiagnosticSeverity severity, uint32_t fileIndex, uint32_t line, std::string message);
		void Fatal(std::string message);

	private:
		AssemblerOptions m_Options;
		AssemblerCpuTraits m_Traits;
		Settings m_Settings;
		std::vector<Settings> m_SettingsStack;
		ExpressionEvaluator m_Evaluator;

		SymbolTable m_Symbols;
		std::unordered_map<std::string, Ref<const Macro>> m_Macros;
		std::vector<Frame> m_Frames;
		std::vector<Conditional> m_Conditionals;
		std::vector<ForwardReference> m_ForwardReferences;

		std::vector<std::string> m_FileNames;
		std::unordered_map<std::string, uint32_t> m_FileIndices;
		std::unordered_map<std::string, Ref<const SourceLines>> m_SourceCache;
		std::unordered_map<std::string, Ref<const std::vector<uint8_t>>> m_BinaryCache;
		std::string m_RootDirectory;

		std::vector<uint8_t> m_Image;
		int64_t m_ImageBase = 0;
		std::optional<int64_t> m_OutputFrom;
		std::optional<int64_t> m_OutputTo;

		std::vector<AssemblerDiagnostic> m_Diagnostics;
		std::vector<SourceMapEntry> m_SourceMap;
		int64_t m_RunStart = 0;
		uint32_t m_RunLength = 0;

		std::string m_Scope;
		std::string m_LineBuffer;
		std::vector<std::string_view> m_Operands;
		int64_t m_Location = 0;
		int64_t m_ObjOffset = 0;
		int64_t m_StatementCounter = 0;
		int64_t m_ReserveCounter = 0;
		uint64_t m_StatementCount = 0;
		uint32_t m_Pass = 0;
		uint32_t m_ErrorCount = 0;
		uint32_t m_MacroInvocations = 0;
		uint32_t m_CurrentFile = 0;
		uint32_t m_CurrentLine = 0;
		bool m_UsedForwardReference = false;
		bool m_Fatal = false;
		// Set while a macro or repeat body is being collected: its lines are parsed but must not report anything.
		bool m_Quiet = false;
		bool m_EndReached = false;
		bool m_AddressErrorReported = false;
	};

}
