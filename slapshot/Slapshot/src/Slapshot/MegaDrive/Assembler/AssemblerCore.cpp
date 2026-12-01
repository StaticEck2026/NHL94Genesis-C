#include "Slapshot/MegaDrive/Assembler/AssemblerCore.h"

#include "Slapshot/MegaDrive/Assembler/AssemblerText.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <system_error>

namespace Slapshot::MegaDrive {

	using namespace AssemblerText;

	enum class AssemblerCore::Directive : uint8_t
	{
		Org, Equ, Assign, Set, Equr, Reg, Dc, Dcb, Ds, Rs, RsSet, RsReset, Even, Odd, Align, Cnop,
		Include, IncludeBinary, Macro, EndMacro, MacroExit, Shift, Repeat, EndRepeat, While, EndWhile,
		If, IfEq, IfNe, IfGt, IfGe, IfLt, IfLe, IfDefined, IfNotDefined, IfStringEqual, IfStringNotEqual,
		IfBlank, IfNotBlank, Else, ElseIf, EndIf, End, Opt, PushOptions, PopOptions, Inform, Fail, Print,
		Obj, ObjEnd, OutputFrom, OutputTo, Ignore
	};

	namespace {

		constexpr int64_t c_MaxAddress = 0xFFFFFFFFll;

		bool IsConditionalOpen(uint8_t id, uint8_t first, uint8_t last)
		{
			return id >= first && id <= last;
		}

		std::string NormalizePath(const std::filesystem::path& path)
		{
			return path.lexically_normal().generic_string();
		}

		// Windows-authored projects often spell a file name with different case than the file on disk.
		// Walks the path one component at a time and matches each without regard to case.
		std::optional<std::filesystem::path> FindIgnoringCase(const std::filesystem::path& path)
		{
			std::error_code error;
			std::filesystem::path resolved = path.is_absolute() ? path.root_path() : std::filesystem::path(".");
			for (const std::filesystem::path& component : path.relative_path())
			{
				std::filesystem::path exact = resolved / component;
				if (component == ".." || component == "." || std::filesystem::exists(exact, error))
				{
					resolved = exact;
					continue;
				}
				std::string wanted = ToLower(component.generic_string());
				bool found = false;
				std::filesystem::directory_iterator iterator(resolved, error);
				for (; !error && iterator != std::filesystem::directory_iterator(); iterator.increment(error))
				{
					if (ToLower(iterator->path().filename().generic_string()) == wanted)
					{
						resolved = iterator->path();
						found = true;
						break;
					}
				}
				if (!found)
					return std::nullopt;
			}
			return resolved;
		}

		std::string Unquote(std::string_view text)
		{
			text = Trim(text);
			std::string characters;
			if (ParseStringLiteral(text, characters))
				return characters;
			return std::string(text);
		}

	}

	AssemblerCore::AssemblerCore(const AssemblerOptions& options, const AssemblerCpuTraits& traits)
		: m_Options(options), m_Traits(traits), m_Evaluator(*this)
	{
	}

	bool AssemblerCore::ParseRegisterAlias(std::string_view, int64_t&)
	{
		return false;
	}

	bool AssemblerCore::ParseRegisterListAlias(std::string_view, int64_t&)
	{
		return false;
	}

	// ---------------------------------------------------------------------------------------------------
	// Entry points and the pass loop
	// ---------------------------------------------------------------------------------------------------

	AssemblyResult AssemblerCore::AssembleFile(const std::filesystem::path& path)
	{
		m_FileNames.clear();
		m_FileIndices.clear();
		m_SourceCache.clear();
		m_BinaryCache.clear();

		std::string name = NormalizePath(path);
		std::optional<std::vector<uint8_t>> bytes = ReadFileBytes(path);
		if (!bytes)
		{
			AssemblyResult result;
			result.Diagnostics.push_back({ DiagnosticSeverity::Error, name, 0, std::format("cannot read source file '{}'", name) });
			return result;
		}
		uint32_t fileIndex = InternFileName(name);
		std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
		return Run(SplitLines(text, fileIndex), NormalizePath(path.parent_path()));
	}

	AssemblyResult AssemblerCore::AssembleSource(std::string_view source, std::string_view sourceName)
	{
		m_FileNames.clear();
		m_FileIndices.clear();
		m_SourceCache.clear();
		m_BinaryCache.clear();

		uint32_t fileIndex = InternFileName(std::string(sourceName));
		return Run(SplitLines(source, fileIndex), NormalizePath(std::filesystem::path(sourceName).parent_path()));
	}

	AssemblyResult AssemblerCore::Run(Ref<const SourceLines> rootLines, const std::string& rootDirectory)
	{
		m_Symbols.Clear();
		m_Fatal = false;
		uint32_t maxPasses = std::max<uint32_t>(m_Options.MaxPasses, 2);

		for (uint32_t pass = 1; pass <= maxPasses; pass++)
		{
			BeginPass(pass, rootLines, rootDirectory);
			RunPass();
			if (m_Fatal)
				break;
			EndPass();
			if (m_Fatal)
				break;
			// Nothing referred to a later definition: the first pass is already final.
			if (pass == 1 && !m_UsedForwardReference)
				break;
			if (pass > 1 && !m_Symbols.ChangedSincePreviousPass())
				break;
			if (pass == maxPasses)
				ReportAt(DiagnosticSeverity::Error, 0, 0, std::format("symbol values did not settle after {} passes (a size or condition depends on a symbol defined later)", maxPasses));
		}
		return BuildResult();
	}

	void AssemblerCore::BeginPass(uint32_t pass, const Ref<const SourceLines>& rootLines, const std::string& rootDirectory)
	{
		m_Pass = pass;
		m_Symbols.BeginPass(pass);
		m_Macros.clear();
		m_Frames.clear();
		m_Conditionals.clear();
		m_ForwardReferences.clear();
		m_Diagnostics.clear();
		m_SourceMap.clear();
		m_Image.clear();
		m_SettingsStack.clear();
		m_ImageBase = 0;
		m_OutputFrom.reset();
		m_OutputTo.reset();
		m_RunLength = 0;
		m_Scope.clear();
		m_Location = 0;
		m_ObjOffset = 0;
		m_ReserveCounter = 0;
		m_StatementCount = 0;
		m_ErrorCount = 0;
		m_MacroInvocations = 0;
		m_CurrentFile = 0;
		m_CurrentLine = 0;
		m_UsedForwardReference = false;
		m_EndReached = false;
		m_AddressErrorReported = false;
		m_RootDirectory = rootDirectory;

		m_Settings.OptimizeAbsoluteShort = m_Options.OptimizeAbsoluteShort;
		m_Settings.OptimizeBackwardBranches = m_Options.OptimizeBackwardBranches;
		m_Settings.OptimizeZeroDisplacement = m_Options.OptimizeZeroDisplacement;
		m_Settings.OptimizeMoveQuick = m_Options.OptimizeMoveQuick;
		m_Settings.OptimizeAddQuick = m_Options.OptimizeAddQuick;
		m_Settings.OptimizeSubQuick = m_Options.OptimizeSubQuick;
		m_Settings.AutoEven = m_Options.AutoEven;
		m_Settings.EnableWarnings = m_Options.EnableWarnings;

		for (const auto& [name, value] : m_Options.Defines)
		{
			if (IsValidSymbolName(name))
				m_Symbols.Define(MakeSymbolKey(name), name, value, SymbolKind::Equate);
			else
				ReportAt(DiagnosticSeverity::Error, 0, 0, std::format("invalid symbol name '{}' in the predefined symbols", name));
		}

		Frame root;
		root.Kind = FrameKind::File;
		root.Lines = rootLines;
		root.Directory = rootDirectory;
		m_Frames.push_back(std::move(root));
	}

	void AssemblerCore::RunPass()
	{
		while (!m_Frames.empty() && !m_Fatal && !m_EndReached)
		{
			Frame& frame = m_Frames.back();
			if (frame.Index >= frame.Lines->size())
			{
				EndFrame();
				continue;
			}

			const SourceLine& source = (*frame.Lines)[frame.Index++];
			m_CurrentFile = source.FileIndex;
			m_CurrentLine = source.Line;
			if (++m_StatementCount > m_Options.MaxStatements)
			{
				Fatal(std::format("more than {} lines were processed; an endless macro, repeat or while loop is likely", m_Options.MaxStatements));
				break;
			}

			// The line is copied because handlers may pop the frame that owns the text.
			const Frame* macroFrame = IsActive() ? NearestMacroFrame() : nullptr;
			if (macroFrame != nullptr && source.Text.find('\\') != std::string::npos)
			{
				if (!SubstituteMacroArguments(source.Text, *macroFrame, m_LineBuffer))
					continue;
			}
			else
				m_LineBuffer = source.Text;

			ProcessLine(m_LineBuffer);
			FlushSourceMap();
		}
		FlushSourceMap();
	}

	void AssemblerCore::EndFrame()
	{
		Frame& frame = m_Frames.back();
		if (m_Conditionals.size() > frame.ConditionalDepth)
		{
			if (frame.Kind == FrameKind::File)
			{
				const Conditional& open = m_Conditionals.back();
				ReportAt(DiagnosticSeverity::Error, open.FileIndex, open.Line, "IF without ENDIF");
			}
			m_Conditionals.resize(frame.ConditionalDepth);
		}

		if (frame.Kind == FrameKind::Repeat && frame.Remaining > 0)
		{
			frame.Remaining--;
			frame.Index = 0;
			return;
		}
		if (frame.Kind == FrameKind::While)
		{
			int64_t value = 0;
			std::string condition = frame.Condition;
			if (EvaluateOperand(condition, value) && value != 0)
			{
				m_Frames.back().Index = 0;
				return;
			}
		}
		m_Frames.pop_back();
	}

	void AssemblerCore::EndPass()
	{
		// A forward reference that never met its definition is an undefined symbol. The same symbol is
		// reported once per line.
		const ForwardReference* previous = nullptr;
		for (const ForwardReference& reference : m_ForwardReferences)
		{
			if (m_Fatal)
				break;
			if (m_Symbols.IsDefinedThisPass(reference.Key))
				continue;
			if (previous != nullptr && previous->Key == reference.Key && previous->Line == reference.Line && previous->FileIndex == reference.FileIndex)
				continue;
			previous = &reference;
			ReportAt(DiagnosticSeverity::Error, reference.FileIndex, reference.Line, std::format("undefined symbol '{}'", reference.Name));
		}
	}

	AssemblyResult AssemblerCore::BuildResult()
	{
		AssemblyResult result;
		result.Diagnostics = std::move(m_Diagnostics);
		result.Success = true;
		for (const AssemblerDiagnostic& diagnostic : result.Diagnostics)
		{
			if (diagnostic.Severity == DiagnosticSeverity::Error)
				result.Success = false;
		}

		int64_t first = m_ImageBase;
		int64_t last = m_ImageBase + static_cast<int64_t>(m_Image.size());
		// .binfrom / .binto (asm80) trim the image to a window.
		if (m_OutputFrom && !m_Image.empty())
			first = std::clamp(*m_OutputFrom, first, last);
		if (m_OutputTo && !m_Image.empty())
			last = std::clamp(*m_OutputTo + 1, first, last);
		result.Origin = static_cast<uint32_t>(first);
		if (last > first)
			result.Binary.assign(m_Image.begin() + (first - m_ImageBase), m_Image.begin() + (last - m_ImageBase));

		for (const SymbolEntry* entry : m_Symbols.DefinedThisPass())
		{
			if (entry->Kind == SymbolKind::Register || entry->Kind == SymbolKind::RegisterList)
				continue;
			result.Symbols.push_back({ entry->Name, entry->Value, entry->Kind == SymbolKind::Label });
		}
		result.SourceMap = std::move(m_SourceMap);
		m_Image.clear();
		return result;
	}

	// ---------------------------------------------------------------------------------------------------
	// Statements
	// ---------------------------------------------------------------------------------------------------

	const AssemblerCore::DirectiveInfo* AssemblerCore::FindDirective(std::string_view lowerName) const
	{
		static const std::unordered_map<std::string_view, DirectiveInfo> s_Directives =
		{
			{ "org", { Directive::Org, 0 } }, { "equ", { Directive::Equ, 0 } }, { "=", { Directive::Assign, 0 } },
			{ "==", { Directive::Equ, 0 } }, { "set", { Directive::Set, 0 } }, { "equr", { Directive::Equr, 0 } },
			{ "reg", { Directive::Reg, 0 } },
			{ "dc", { Directive::Dc, 0 } }, { "dcb", { Directive::Dcb, 0 } }, { "ds", { Directive::Ds, 0 } },
			{ "db", { Directive::Dc, 1 } }, { "defb", { Directive::Dc, 1 } }, { "defm", { Directive::Dc, 1 } },
			{ "dm", { Directive::Dc, 1 } }, { "byte", { Directive::Dc, 1 } }, { "dw", { Directive::Dc, 2 } },
			{ "defw", { Directive::Dc, 2 } }, { "word", { Directive::Dc, 2 } }, { "dd", { Directive::Dc, 4 } },
			{ "defs", { Directive::Ds, 1 } }, { "blk", { Directive::Dcb, 0 } },
			{ "rs", { Directive::Rs, 0 } }, { "rsset", { Directive::RsSet, 0 } }, { "rsreset", { Directive::RsReset, 0 } },
			{ "even", { Directive::Even, 0 } }, { "odd", { Directive::Odd, 0 } }, { "align", { Directive::Align, 0 } },
			{ "cnop", { Directive::Cnop, 0 } },
			{ "include", { Directive::Include, 0 } }, { "incbin", { Directive::IncludeBinary, 0 } },
			{ "binclude", { Directive::IncludeBinary, 0 } },
			{ "macro", { Directive::Macro, 0 } }, { "endm", { Directive::EndMacro, 0 } }, { "mexit", { Directive::MacroExit, 0 } },
			{ "exitm", { Directive::MacroExit, 0 } }, { "shift", { Directive::Shift, 0 } },
			{ "rept", { Directive::Repeat, 0 } }, { "endr", { Directive::EndRepeat, 0 } },
			{ "while", { Directive::While, 0 } }, { "endw", { Directive::EndWhile, 0 } },
			{ "if", { Directive::If, 0 } }, { "ifeq", { Directive::IfEq, 0 } }, { "ifne", { Directive::IfNe, 0 } },
			{ "ifgt", { Directive::IfGt, 0 } }, { "ifge", { Directive::IfGe, 0 } }, { "iflt", { Directive::IfLt, 0 } },
			{ "ifle", { Directive::IfLe, 0 } }, { "ifd", { Directive::IfDefined, 0 } }, { "ifdef", { Directive::IfDefined, 0 } },
			{ "ifnd", { Directive::IfNotDefined, 0 } }, { "ifndef", { Directive::IfNotDefined, 0 } },
			{ "ifc", { Directive::IfStringEqual, 0 } }, { "ifnc", { Directive::IfStringNotEqual, 0 } },
			{ "ifb", { Directive::IfBlank, 0 } }, { "ifnb", { Directive::IfNotBlank, 0 } },
			{ "else", { Directive::Else, 0 } }, { "elseif", { Directive::ElseIf, 0 } }, { "elif", { Directive::ElseIf, 0 } },
			{ "endif", { Directive::EndIf, 0 } }, { "endc", { Directive::EndIf, 0 } },
			{ "end", { Directive::End, 0 } }, { "opt", { Directive::Opt, 0 } }, { "pusho", { Directive::PushOptions, 0 } },
			{ "popo", { Directive::PopOptions, 0 } }, { "inform", { Directive::Inform, 0 } }, { "fail", { Directive::Fail, 0 } },
			{ "printt", { Directive::Print, 0 } }, { "printv", { Directive::Print, 0 } }, { "echo", { Directive::Print, 0 } },
			{ "obj", { Directive::Obj, 0 } }, { "objend", { Directive::ObjEnd, 0 } }, { "phase", { Directive::Obj, 0 } },
			{ "dephase", { Directive::ObjEnd, 0 } }, { "unphase", { Directive::ObjEnd, 0 } },
			{ "binfrom", { Directive::OutputFrom, 0 } }, { "binto", { Directive::OutputTo, 0 } },
			{ "list", { Directive::Ignore, 0 } }, { "nolist", { Directive::Ignore, 0 } }, { "page", { Directive::Ignore, 0 } },
			{ "nopage", { Directive::Ignore, 0 } }, { "title", { Directive::Ignore, 0 } }, { "ttl", { Directive::Ignore, 0 } },
			{ "subttl", { Directive::Ignore, 0 } }, { "plen", { Directive::Ignore, 0 } }, { "llen", { Directive::Ignore, 0 } },
			{ "spc", { Directive::Ignore, 0 } }, { "section", { Directive::Ignore, 0 } }, { "pushs", { Directive::Ignore, 0 } },
			{ "pops", { Directive::Ignore, 0 } }, { "xdef", { Directive::Ignore, 0 } }, { "xref", { Directive::Ignore, 0 } },
			{ "public", { Directive::Ignore, 0 } }, { "global", { Directive::Ignore, 0 } }, { "extern", { Directive::Ignore, 0 } },
			{ "idnt", { Directive::Ignore, 0 } }, { "cpu", { Directive::Ignore, 0 } }, { "machine", { Directive::Ignore, 0 } },
			{ "mc68000", { Directive::Ignore, 0 } }, { "engine", { Directive::Ignore, 0 } },
		};
		auto iterator = s_Directives.find(lowerName);
		return iterator == s_Directives.end() ? nullptr : &iterator->second;
	}

	AssemblerCore::TokenClass AssemblerCore::ClassifyToken(std::string_view token) const
	{
		TokenClass result;
		result.Base = ToLower(token);

		// A whole-token macro name wins, so a macro may be called "print.all".
		if (m_Macros.contains(result.Base))
		{
			result.IsMacro = true;
			return result;
		}

		size_t dot = result.Base.rfind('.');
		if (dot != std::string::npos && dot > 0 && dot + 2 == result.Base.size())
		{
			char suffix = result.Base.back();
			if (suffix == 'b' || suffix == 'w' || suffix == 'l' || suffix == 's')
			{
				result.Size = suffix;
				result.Base.resize(dot);
			}
		}

		result.IsMacro = m_Macros.contains(result.Base);
		result.DirectiveEntry = FindDirective(result.Base);
		if (result.DirectiveEntry == nullptr && m_Traits.DotDirectives && result.Base.size() > 1 && result.Base[0] == '.')
		{
			result.DirectiveEntry = FindDirective(std::string_view(result.Base).substr(1));
			if (result.DirectiveEntry != nullptr)
				result.Base.erase(0, 1);
		}
		result.IsInstruction = IsInstruction(result.Base);
		return result;
	}

	bool AssemblerCore::IsLabelDirective(std::string_view token) const
	{
		if (token.empty())
			return false;
		if (token[0] == '=')
			return true;
		TokenClass tokenClass = ClassifyToken(token);
		if (tokenClass.DirectiveEntry == nullptr || tokenClass.IsMacro)
			return false;
		switch (tokenClass.DirectiveEntry->Id)
		{
			case Directive::Equ:
			case Directive::Set:
			case Directive::Equr:
			case Directive::Reg:
			case Directive::Macro:
			case Directive::Rs:
				return true;
			default:
				return false;
		}
	}

	bool AssemblerCore::ParseStatement(std::string_view line, Statement& statement)
	{
		statement = {};
		size_t size = line.size();
		bool columnOne = size > 0 && !IsSpace(line[0]);

		auto skipSpaces = [&](size_t& position)
		{
			while (position < size && IsSpace(line[position]))
				position++;
		};
		auto readToken = [&](size_t& position)
		{
			size_t start = position;
			if (position < size && line[position] == '=')
			{
				position++;
				if (position < size && line[position] == '=')
					position++;
			}
			else
			{
				while (position < size && !IsSpace(line[position]) && line[position] != ':' && line[position] != '=')
					position++;
			}
			return line.substr(start, position - start);
		};

		size_t position = 0;
		skipSpaces(position);
		if (position == size)
			return false;

		std::string_view first = readToken(position);
		if (first.empty())
		{
			if (IsActive())
				Error("a label is missing before ':'");
			return false;
		}

		bool isLabel = false;
		if (first[0] != '=')
		{
			if (position < size && line[position] == ':')
			{
				isLabel = true;
				while (position < size && line[position] == ':')
					position++;
			}
			else
			{
				size_t peek = position;
				skipSpaces(peek);
				std::string_view second = readToken(peek);
				bool secondTakesLabel = IsLabelDirective(second);
				TokenClass firstClass = ClassifyToken(first);
				bool firstIsKeyword = firstClass.DirectiveEntry != nullptr || firstClass.IsMacro;
				// Column 1 normally holds a label. A directive or macro name there (ENDM, ENDIF, END...) is
				// taken as such unless a symbol definition follows it.
				if (columnOne)
					isLabel = secondTakesLabel || !(firstIsKeyword || (m_Traits.InstructionsInColumnOne && firstClass.IsInstruction));
				else
					isLabel = secondTakesLabel && !firstIsKeyword && !firstClass.IsInstruction;
			}
		}

		std::string_view mnemonic = first;
		if (isLabel)
		{
			statement.Label = first;
			skipSpaces(position);
			if (position == size)
				return true;
			mnemonic = readToken(position);
			if (mnemonic.empty())
			{
				if (IsActive())
					Error(std::format("unexpected '{}' after the label", line.substr(position, 1)));
				return true;
			}
		}

		statement.Mnemonic = mnemonic;
		TokenClass mnemonicClass = ClassifyToken(mnemonic);
		statement.Base = std::move(mnemonicClass.Base);
		statement.Size = mnemonicClass.Size;
		statement.OperandField = Trim(line.substr(position));
		return true;
	}

	void AssemblerCore::ProcessLine(std::string_view line)
	{
		// '*' in column 1 starts a comment line.
		if (!line.empty() && line[0] == '*')
			return;
		line = line.substr(0, FindCommentStart(line));

		m_StatementCounter = ProgramCounter();
		Statement statement;
		if (!ParseStatement(line, statement))
			return;

		if (!IsActive())
		{
			ProcessInactiveStatement(statement);
			return;
		}

		if (statement.Mnemonic.empty())
		{
			DefineLabel(statement.Label);
			return;
		}

		auto macro = m_Macros.find(statement.Base);
		if (macro == m_Macros.end() && statement.Size != 0)
			macro = m_Macros.find(ToLower(statement.Mnemonic));
		if (macro != m_Macros.end())
		{
			if (!statement.Label.empty())
				DefineLabel(statement.Label);
			InvokeMacro(macro->second, statement);
			return;
		}

		const DirectiveInfo* directive = FindDirective(statement.Base);
		if (directive != nullptr && directive->Id == Directive::Set && IsInstruction(statement.Base))
		{
			// Z80 has a SET instruction (set 3,a); the directive takes a label and a single value.
			SplitOperands(statement.OperandField, true, m_Operands);
			if (statement.Label.empty() || m_Operands.size() > 1)
				directive = nullptr;
		}
		if (directive != nullptr)
		{
			ExecuteDirective(*directive, statement);
			return;
		}

		if (IsInstruction(statement.Base))
		{
			if (m_Traits.AlignedInstructions && m_Settings.AutoEven)
				AutoEven();
			if (!statement.Label.empty())
				DefineLabel(statement.Label);
			if (m_Traits.AlignedInstructions && (ProgramCounter() & 1) != 0)
				Error("instruction at an odd address (use EVEN before it)");
			AssembleInstruction(statement.Base, statement.Size, statement.OperandField);
			return;
		}

		if (!statement.Label.empty())
			DefineLabel(statement.Label);
		Error(std::format("unknown instruction, directive or macro '{}'", statement.Mnemonic));
	}

	void AssemblerCore::ProcessInactiveStatement(const Statement& statement)
	{
		// Inside a false conditional only the conditional structure is followed.
		const DirectiveInfo* directive = statement.Mnemonic.empty() ? nullptr : FindDirective(statement.Base);
		if (directive == nullptr)
			return;
		uint8_t id = static_cast<uint8_t>(directive->Id);
		if (IsConditionalOpen(id, static_cast<uint8_t>(Directive::If), static_cast<uint8_t>(Directive::IfNotBlank)))
			DirectiveIf(*directive, statement, false);
		else if (directive->Id == Directive::Else)
			DirectiveElse(statement, false);
		else if (directive->Id == Directive::ElseIf)
			DirectiveElse(statement, true);
		else if (directive->Id == Directive::EndIf)
			DirectiveEndIf();
	}

	void AssemblerCore::DefineStatementLabel(const Statement& statement)
	{
		if (!statement.Label.empty())
			DefineLabel(statement.Label);
	}

	void AssemblerCore::ExecuteDirective(const DirectiveInfo& info, const Statement& statement)
	{
		uint32_t size = info.ForcedSize;
		if (size == 0)
		{
			switch (statement.Size)
			{
				case 'b': size = 1; break;
				case 'w': size = 2; break;
				case 'l': size = 4; break;
				default: size = m_Traits.DefaultDataSize; break;
			}
		}

		switch (info.Id)
		{
			case Directive::Equ: DirectiveEquate(statement, SymbolKind::Equate); return;
			case Directive::Assign:
			case Directive::Set: DirectiveEquate(statement, SymbolKind::Variable); return;
			case Directive::Equr: DirectiveRegisterAlias(statement, false); return;
			case Directive::Reg: DirectiveRegisterAlias(statement, true); return;
			case Directive::Macro: DirectiveMacro(statement); return;
			case Directive::Rs: DirectiveReserve(statement, size); return;
			case Directive::Dc:
			case Directive::Dcb:
			case Directive::Ds:
				// With automatic alignment the label must name the aligned address.
				if (size > 1 && m_Settings.AutoEven)
					AutoEven();
				DefineStatementLabel(statement);
				if (info.Id == Directive::Dc)
					DirectiveData(statement, size);
				else if (info.Id == Directive::Dcb)
					DirectiveDataBlock(statement, size);
				else
					DirectiveSpace(statement, size);
				return;
			default:
				break;
		}

		// Alignment directives move the location first so that a label on the same line names the aligned address.
		if (info.Id == Directive::Even)
			AlignTo(2, 0);
		else if (info.Id == Directive::Odd)
			AlignTo(2, 1);
		else if (info.Id == Directive::Align)
			DirectiveAlign(statement);
		else if (info.Id == Directive::Cnop)
			DirectiveCnop(statement);

		// Conditionals do not define labels in asm68k either, but a label on such a line is harmless.
		DefineStatementLabel(statement);

		int64_t value = 0;
		switch (info.Id)
		{
			case Directive::Org:
				if (EvaluateSingleOperand(statement, "an address", value))
				{
					if (value < 0 || value > c_MaxAddress)
						Error(std::format("ORG address ${:X} is outside the 32-bit address space", static_cast<uint64_t>(value)));
					else
					{
						// The operand is a run-time address, so "org savedPosition" also works inside obj/objend.
						m_Location = value - m_ObjOffset;
					}
				}
				break;
			case Directive::RsSet:
				if (EvaluateSingleOperand(statement, "a value", value))
					m_ReserveCounter = value;
				break;
			case Directive::RsReset:
				m_ReserveCounter = 0;
				if (!statement.OperandField.empty() && EvaluateSingleOperand(statement, "a value", value))
					m_ReserveCounter = value;
				break;
			case Directive::Include: DirectiveInclude(statement); break;
			case Directive::IncludeBinary: DirectiveIncludeBinary(statement); break;
			case Directive::EndMacro: Error("ENDM without MACRO"); break;
			case Directive::EndRepeat: Error("ENDR without REPT"); break;
			case Directive::EndWhile: Error("ENDW without WHILE"); break;
			case Directive::MacroExit:
				if (NearestMacroFrame() == nullptr)
					Error("MEXIT outside a macro");
				else
					ExitMacro();
				break;
			case Directive::Shift:
				if (Frame* frame = NearestMacroFrame())
				{
					if (!frame->Arguments.empty())
						frame->Arguments.erase(frame->Arguments.begin());
				}
				else
					Error("SHIFT outside a macro");
				break;
			case Directive::Repeat: DirectiveRepeat(statement); break;
			case Directive::While: DirectiveWhile(statement); break;
			case Directive::If: case Directive::IfEq: case Directive::IfNe: case Directive::IfGt: case Directive::IfGe:
			case Directive::IfLt: case Directive::IfLe: case Directive::IfDefined: case Directive::IfNotDefined:
			case Directive::IfStringEqual: case Directive::IfStringNotEqual: case Directive::IfBlank: case Directive::IfNotBlank:
				DirectiveIf(info, statement, true);
				break;
			case Directive::Else: DirectiveElse(statement, false); break;
			case Directive::ElseIf: DirectiveElse(statement, true); break;
			case Directive::EndIf: DirectiveEndIf(); break;
			case Directive::End: m_EndReached = true; break;
			case Directive::Opt: DirectiveOpt(statement); break;
			case Directive::PushOptions: m_SettingsStack.push_back(m_Settings); break;
			case Directive::PopOptions:
				if (m_SettingsStack.empty())
					Error("POPO without PUSHO");
				else
				{
					m_Settings = m_SettingsStack.back();
					m_SettingsStack.pop_back();
				}
				break;
			case Directive::Inform: DirectiveInform(statement); break;
			case Directive::Fail: DirectiveMessage(statement, DiagnosticSeverity::Error); break;
			case Directive::Print: DirectiveMessage(statement, DiagnosticSeverity::Note); break;
			case Directive::Obj:
				if (EvaluateSingleOperand(statement, "an address", value))
					m_ObjOffset = value - m_Location;
				break;
			case Directive::ObjEnd: m_ObjOffset = 0; break;
			case Directive::OutputFrom:
				if (EvaluateSingleOperand(statement, "an address", value))
					m_OutputFrom = value;
				break;
			case Directive::OutputTo:
				if (EvaluateSingleOperand(statement, "an address", value))
					m_OutputTo = value;
				break;
			default:
				break;
		}
	}

	// ---------------------------------------------------------------------------------------------------
	// Symbols
	// ---------------------------------------------------------------------------------------------------

	std::string AssemblerCore::MakeSymbolKey(std::string_view name) const
	{
		std::string key;
		bool local = !name.empty() && (name[0] == '.' || name[0] == '@');
		if (local)
		{
			key.reserve(m_Scope.size() + name.size());
			key = m_Scope;
		}
		key += name;
		if (!m_Options.CaseSensitiveSymbols)
		{
			for (char& c : key)
				c = ToLower(c);
		}
		return key;
	}

	std::string AssemblerCore::DisplayName(std::string_view name) const
	{
		bool local = !name.empty() && (name[0] == '.' || name[0] == '@');
		return local ? m_Scope + std::string(name) : std::string(name);
	}

	bool AssemblerCore::IsValidSymbolName(std::string_view name) const
	{
		if (name.empty() || !IsIdentifierStart(name[0]))
			return false;
		for (char c : name)
		{
			if (!IsIdentifierChar(c))
				return false;
		}
		// A lone '.' or '@' is not a name.
		return name.size() > 1 || IsAlpha(name[0]) || name[0] == '_';
	}

	void AssemblerCore::DefineSymbol(std::string_view name, int64_t value, SymbolKind kind)
	{
		if (!IsValidSymbolName(name))
		{
			Error(std::format("invalid symbol name '{}'", name));
			return;
		}
		if (m_Symbols.Define(MakeSymbolKey(name), DisplayName(name), value, kind) == DefineResult::Duplicate)
			Error(std::format("symbol '{}' is already defined", DisplayName(name)));
	}

	void AssemblerCore::DefineLabel(std::string_view name)
	{
		DefineSymbol(name, ProgramCounter(), SymbolKind::Label);
		// A global label starts a new scope for local labels.
		if (!name.empty() && name[0] != '.' && name[0] != '@' && IsValidSymbolName(name))
			m_Scope = name;
	}

	const SymbolEntry* AssemblerCore::FindDefinedSymbol(std::string_view name) const
	{
		if (name.empty() || !IsIdentifierStart(name[0]))
			return nullptr;
		const SymbolEntry* entry = m_Symbols.Find(MakeSymbolKey(name));
		return (entry != nullptr && entry->PassDefined == m_Pass) ? entry : nullptr;
	}

	bool AssemblerCore::ResolveSymbol(std::string_view name, int64_t& value, bool& known)
	{
		if (name.size() == 4)
		{
			if (EqualsIgnoreCase(name, "narg"))
			{
				const Frame* frame = NearestMacroFrame();
				value = frame != nullptr ? static_cast<int64_t>(frame->Arguments.size()) : 0;
				known = true;
				return true;
			}
			if (EqualsIgnoreCase(name, "__rs"))
			{
				value = m_ReserveCounter;
				known = true;
				return true;
			}
		}

		std::string key = MakeSymbolKey(name);
		const SymbolEntry* entry = m_Symbols.Find(key);
		if (entry != nullptr && (entry->Kind == SymbolKind::Register || entry->Kind == SymbolKind::RegisterList))
		{
			Error(std::format("register name '{}' cannot be used as a value", name));
			value = 0;
			known = true;
			return true;
		}
		if (entry != nullptr && entry->PassDefined == m_Pass)
		{
			value = entry->Value;
			known = true;
			return true;
		}

		m_UsedForwardReference = true;
		if (m_ForwardReferences.empty() || m_ForwardReferences.back().Key != key || m_ForwardReferences.back().Line != m_CurrentLine
			|| m_ForwardReferences.back().FileIndex != m_CurrentFile)
			m_ForwardReferences.push_back({ std::move(key), DisplayName(name), m_CurrentFile, m_CurrentLine });

		known = false;
		if (entry != nullptr && entry->PassDefined != 0)
		{
			value = entry->Value;
			return true;
		}
		value = 0;
		return false;
	}

	bool AssemblerCore::IsSymbolDefined(std::string_view name)
	{
		return FindDefinedSymbol(name) != nullptr;
	}

	void AssemblerCore::ReportExpressionError(const std::string& message)
	{
		Error(message);
	}

	bool AssemblerCore::EvaluateExpression(std::string_view text, ExpressionValue& result)
	{
		return m_Evaluator.Evaluate(text, result);
	}

	bool AssemblerCore::EvaluateOperand(std::string_view text, int64_t& value)
	{
		ExpressionValue result;
		if (!m_Evaluator.Evaluate(text, result))
			return false;
		value = result.Value;
		return true;
	}

	bool AssemblerCore::EvaluateSingleOperand(const Statement& statement, const char* what, int64_t& value)
	{
		SplitOperands(statement.OperandField, true, m_Operands);
		if (m_Operands.size() != 1 || m_Operands[0].empty())
		{
			Error(std::format("{} needs {}", ToLower(statement.Mnemonic), what));
			return false;
		}
		return EvaluateOperand(m_Operands[0], value);
	}

	// ---------------------------------------------------------------------------------------------------
	// Symbol and data directives
	// ---------------------------------------------------------------------------------------------------

	void AssemblerCore::DirectiveEquate(const Statement& statement, SymbolKind kind)
	{
		if (statement.Label.empty())
		{
			Error(std::format("{} needs a symbol name before it", ToLower(statement.Mnemonic)));
			return;
		}
		int64_t value = 0;
		// The symbol is defined even when its expression is bad, so one mistake does not cascade.
		EvaluateSingleOperand(statement, "a value", value);
		DefineSymbol(statement.Label, value, kind);
	}

	void AssemblerCore::DirectiveRegisterAlias(const Statement& statement, bool list)
	{
		if (statement.Label.empty())
		{
			Error(std::format("{} needs a symbol name before it", ToLower(statement.Mnemonic)));
			return;
		}
		int64_t value = 0;
		std::string_view text = statement.OperandField;
		size_t blank = text.find_first_of(" \t");
		if (blank != std::string_view::npos)
			text = text.substr(0, blank);
		bool parsed = list ? ParseRegisterListAlias(text, value) : ParseRegisterAlias(text, value);
		if (!parsed)
		{
			Error(std::format("'{}' is not a register{}", text, list ? " list" : ""));
			return;
		}
		DefineSymbol(statement.Label, value, list ? SymbolKind::RegisterList : SymbolKind::Register);
	}

	void AssemblerCore::DirectiveData(const Statement& statement, uint32_t size)
	{
		if (size > 1 && m_Traits.AlignedInstructions && (ProgramCounter() & 1) != 0)
			Warning("word or long data at an odd address");

		SplitOperands(statement.OperandField, true, m_Operands);
		if (m_Operands.empty())
		{
			Error(std::format("{} needs at least one value", ToLower(statement.Mnemonic)));
			return;
		}

		// Operands are copied out because evaluating may reuse the shared operand buffer.
		std::vector<std::string_view> operands = m_Operands;
		std::string characters;
		for (std::string_view operand : operands)
		{
			if (operand.empty())
			{
				Error("a value is missing between commas");
				continue;
			}
			if (size == 1 && ParseStringLiteral(operand, characters))
			{
				for (char c : characters)
					EmitByte(static_cast<uint8_t>(c));
				continue;
			}

			ExpressionValue value;
			if (EvaluateExpression(operand, value))
			{
				int64_t minimum = size == 1 ? -0x80ll : size == 2 ? -0x8000ll : -0x80000000ll;
				int64_t maximum = size == 1 ? 0xFFll : size == 2 ? 0xFFFFll : 0xFFFFFFFFll;
				if (value.Value < minimum || value.Value > maximum)
					ValueError(value, std::format("value {} does not fit in {} byte{}", value.Value, size, size == 1 ? "" : "s"));
			}
			EmitValue(value.Value, size);
		}
	}

	void AssemblerCore::DirectiveDataBlock(const Statement& statement, uint32_t size)
	{
		SplitOperands(statement.OperandField, true, m_Operands);
		if (m_Operands.empty() || m_Operands.size() > 2)
		{
			Error("dcb needs a count and an optional value");
			return;
		}
		std::string_view countText = m_Operands[0];
		std::string_view valueText = m_Operands.size() == 2 ? m_Operands[1] : std::string_view("0");

		int64_t count = 0;
		int64_t value = 0;
		if (!EvaluateOperand(countText, count) || !EvaluateOperand(valueText, value))
			return;
		if (count < 0 || count > m_Options.MaxOutputSize || count * size > m_Options.MaxOutputSize)
		{
			Error(std::format("block of {} x {} bytes is negative or larger than the maximum output size", count, size));
			return;
		}
		for (int64_t index = 0; index < count && !m_Fatal; index++)
			EmitValue(value, size);
	}

	void AssemblerCore::DirectiveSpace(const Statement& statement, uint32_t size)
	{
		SplitOperands(statement.OperandField, true, m_Operands);
		if (m_Operands.empty() || m_Operands.size() > 2)
		{
			Error("ds needs a count");
			return;
		}
		std::string_view countText = m_Operands[0];
		std::string_view valueText = m_Operands.size() == 2 ? m_Operands[1] : std::string_view("0");

		int64_t count = 0;
		int64_t value = 0;
		if (!EvaluateOperand(countText, count) || !EvaluateOperand(valueText, value))
			return;
		if (count < 0 || count > m_Options.MaxOutputSize || count * size > m_Options.MaxOutputSize)
		{
			Error(std::format("reserving {} x {} bytes is negative or larger than the maximum output size", count, size));
			return;
		}
		if (size == 1 || value == 0)
			EmitFill(count * size, static_cast<uint8_t>(value));
		else
		{
			for (int64_t index = 0; index < count && !m_Fatal; index++)
				EmitValue(value, size);
		}
	}

	void AssemblerCore::DirectiveReserve(const Statement& statement, uint32_t size)
	{
		int64_t count = 0;
		if (!EvaluateSingleOperand(statement, "a count", count))
			return;
		if (size > 1 && m_Settings.AutoEven)
			m_ReserveCounter += m_ReserveCounter & 1;
		if (!statement.Label.empty())
			DefineSymbol(statement.Label, m_ReserveCounter, SymbolKind::Equate);
		m_ReserveCounter = static_cast<int64_t>(static_cast<uint64_t>(m_ReserveCounter) + static_cast<uint64_t>(count) * size);
	}

	void AssemblerCore::DirectiveAlign(const Statement& statement)
	{
		SplitOperands(statement.OperandField, true, m_Operands);
		if (m_Operands.empty() || m_Operands.size() > 2)
		{
			Error("align needs a boundary");
			return;
		}
		int64_t boundary = 0;
		if (!EvaluateOperand(m_Operands[0], boundary))
			return;
		if (m_Options.AlignIsPowerOfTwo)
		{
			if (boundary < 0 || boundary > 24)
			{
				Error(std::format("align {} is out of range (the operand is a power of two, 0-24)", boundary));
				return;
			}
			boundary = 1ll << boundary;
		}
		if (boundary <= 0 || boundary > m_Options.MaxOutputSize)
		{
			Error(std::format("alignment {} is out of range", boundary));
			return;
		}
		AlignTo(boundary, 0);
	}

	void AssemblerCore::DirectiveCnop(const Statement& statement)
	{
		SplitOperands(statement.OperandField, true, m_Operands);
		if (m_Operands.size() != 2)
		{
			Error("cnop needs an offset and an alignment");
			return;
		}
		std::string_view offsetText = m_Operands[0];
		std::string_view boundaryText = m_Operands[1];
		int64_t offset = 0;
		int64_t boundary = 0;
		if (!EvaluateOperand(offsetText, offset) || !EvaluateOperand(boundaryText, boundary))
			return;
		if (boundary <= 0 || boundary > m_Options.MaxOutputSize || offset < 0 || offset >= boundary)
		{
			Error(std::format("cnop {},{} is out of range", offset, boundary));
			return;
		}
		AlignTo(boundary, offset);
	}

	// ---------------------------------------------------------------------------------------------------
	// Files
	// ---------------------------------------------------------------------------------------------------

	uint32_t AssemblerCore::InternFileName(const std::string& name)
	{
		auto [iterator, inserted] = m_FileIndices.try_emplace(name, static_cast<uint32_t>(m_FileNames.size()));
		if (inserted)
			m_FileNames.push_back(name);
		return iterator->second;
	}

	Ref<AssemblerCore::SourceLines> AssemblerCore::SplitLines(std::string_view text, uint32_t fileIndex) const
	{
		Ref<SourceLines> lines = CreateRef<SourceLines>();
		size_t position = 0;
		uint32_t lineNumber = 1;
		while (position < text.size())
		{
			size_t end = position;
			while (end < text.size() && text[end] != '\n' && text[end] != '\r')
				end++;
			std::string_view line = text.substr(position, end - position);
			// DOS end-of-file marker
			if (!line.empty() && line.back() == '\x1A')
				line.remove_suffix(1);
			lines->push_back({ std::string(line), fileIndex, lineNumber++ });
			if (end < text.size() && text[end] == '\r' && end + 1 < text.size() && text[end + 1] == '\n')
				end++;
			position = end + 1;
		}
		return lines;
	}

	std::optional<std::vector<uint8_t>> AssemblerCore::ReadFileBytes(const std::filesystem::path& path) const
	{
		if (m_Options.ReadFile)
			return m_Options.ReadFile(path);

		std::error_code error;
		std::filesystem::path actual = path;
		if (!std::filesystem::is_regular_file(actual, error))
		{
			std::optional<std::filesystem::path> found = FindIgnoringCase(path);
			if (!found || !std::filesystem::is_regular_file(*found, error))
				return std::nullopt;
			actual = *found;
		}

		std::ifstream stream(actual, std::ios::binary);
		if (!stream)
			return std::nullopt;
		std::vector<uint8_t> bytes;
		char buffer[65536];
		while (stream.read(buffer, sizeof(buffer)) || stream.gcount() > 0)
			bytes.insert(bytes.end(), buffer, buffer + stream.gcount());
		return bytes;
	}

	std::string AssemblerCore::CurrentDirectory() const
	{
		for (auto frame = m_Frames.rbegin(); frame != m_Frames.rend(); ++frame)
		{
			if (frame->Kind == FrameKind::File)
				return frame->Directory;
		}
		return m_RootDirectory;
	}

	bool AssemblerCore::LoadFile(std::string_view writtenPath, LoadedFile& file)
	{
		std::string text(writtenPath);
		std::replace(text.begin(), text.end(), '\\', '/');
		std::filesystem::path path(text);

		// Search order: beside the including file, beside the top-level file, the path as written, then the
		// include directories.
		std::vector<std::string> candidates;
		auto add = [&](const std::filesystem::path& candidate)
		{
			std::string name = NormalizePath(candidate);
			if (std::find(candidates.begin(), candidates.end(), name) == candidates.end())
				candidates.push_back(std::move(name));
		};
		if (path.is_absolute())
			add(path);
		else
		{
			add(std::filesystem::path(CurrentDirectory()) / path);
			add(std::filesystem::path(m_RootDirectory) / path);
			add(path);
			for (const std::filesystem::path& directory : m_Options.IncludeDirectories)
				add(directory / path);
		}

		for (const std::string& candidate : candidates)
		{
			auto cached = m_BinaryCache.find(candidate);
			if (cached != m_BinaryCache.end())
			{
				file.Name = candidate;
				file.Data = cached->second;
				return true;
			}
			std::optional<std::vector<uint8_t>> bytes = ReadFileBytes(candidate);
			if (bytes)
			{
				file.Name = candidate;
				file.Data = CreateRef<const std::vector<uint8_t>>(std::move(*bytes));
				m_BinaryCache.emplace(candidate, file.Data);
				return true;
			}
		}
		return false;
	}

	void AssemblerCore::DirectiveInclude(const Statement& statement)
	{
		std::string_view field = statement.OperandField;
		std::string name;
		if (!field.empty() && (field[0] == '"' || field[0] == '\''))
		{
			size_t close = field.find(field[0], 1);
			name = std::string(field.substr(1, close == std::string_view::npos ? close : close - 1));
		}
		else
			name = std::string(field.substr(0, field.find_first_of(" \t")));
		if (name.empty())
		{
			Error("include needs a file name");
			return;
		}

		uint32_t depth = 0;
		for (const Frame& frame : m_Frames)
			depth += frame.Kind == FrameKind::File ? 1 : 0;
		if (depth > m_Options.MaxIncludeDepth)
		{
			Error(std::format("includes are nested more than {} deep (does '{}' include itself?)", m_Options.MaxIncludeDepth, name));
			return;
		}

		LoadedFile file;
		if (!LoadFile(name, file))
		{
			Error(std::format("include file '{}' not found", name));
			return;
		}

		auto cached = m_SourceCache.find(file.Name);
		if (cached == m_SourceCache.end())
		{
			std::string_view text(reinterpret_cast<const char*>(file.Data->data()), file.Data->size());
			cached = m_SourceCache.emplace(file.Name, SplitLines(text, InternFileName(file.Name))).first;
		}

		Frame frame;
		frame.Kind = FrameKind::File;
		frame.Lines = cached->second;
		frame.ConditionalDepth = m_Conditionals.size();
		frame.Directory = NormalizePath(std::filesystem::path(file.Name).parent_path());
		m_Frames.push_back(std::move(frame));
	}

	void AssemblerCore::DirectiveIncludeBinary(const Statement& statement)
	{
		SplitOperands(statement.OperandField, true, m_Operands);
		if (m_Operands.empty() || m_Operands.size() > 3 || m_Operands[0].empty())
		{
			Error("incbin needs a file name, then an optional offset and length");
			return;
		}
		std::string name = Unquote(m_Operands[0]);
		std::string_view offsetText = m_Operands.size() > 1 ? m_Operands[1] : std::string_view();
		std::string_view lengthText = m_Operands.size() > 2 ? m_Operands[2] : std::string_view();

		int64_t offset = 0;
		int64_t length = -1;
		if (!offsetText.empty() && !EvaluateOperand(offsetText, offset))
			return;
		if (!lengthText.empty() && !EvaluateOperand(lengthText, length))
			return;

		LoadedFile file;
		if (!LoadFile(name, file))
		{
			Error(std::format("binary file '{}' not found", name));
			return;
		}
		int64_t fileSize = static_cast<int64_t>(file.Data->size());
		if (lengthText.empty())
			length = fileSize - offset;
		if (offset < 0 || length < 0 || offset > fileSize || length > fileSize - offset)
		{
			Error(std::format("offset {} and length {} are outside '{}' ({} bytes)", offset, length, name, fileSize));
			return;
		}
		if (length > m_Options.MaxOutputSize)
		{
			Fatal(std::format("the output is larger than the maximum of {} bytes", m_Options.MaxOutputSize));
			return;
		}
		const uint8_t* data = file.Data->data() + offset;
		for (int64_t index = 0; index < length && !m_Fatal; index++)
			EmitByte(data[index]);
	}

	// ---------------------------------------------------------------------------------------------------
	// Macros, repeats, conditionals
	// ---------------------------------------------------------------------------------------------------

	AssemblerCore::Frame* AssemblerCore::NearestMacroFrame()
	{
		// Arguments reach into repeat blocks of the macro body, but not into a file the macro includes.
		for (auto frame = m_Frames.rbegin(); frame != m_Frames.rend(); ++frame)
		{
			if (frame->Kind == FrameKind::Macro)
				return &*frame;
			if (frame->Kind == FrameKind::File)
				return nullptr;
		}
		return nullptr;
	}

	void AssemblerCore::ExitMacro()
	{
		while (!m_Frames.empty())
		{
			bool wasMacro = m_Frames.back().Kind == FrameKind::Macro;
			m_Conditionals.resize(std::min(m_Conditionals.size(), m_Frames.back().ConditionalDepth));
			m_Frames.pop_back();
			if (wasMacro)
				break;
		}
	}

	bool AssemblerCore::CollectBlock(Directive open, Directive close, SourceLines& lines)
	{
		// The body is taken raw from the frame being read; macro arguments are substituted when it runs.
		Frame& frame = m_Frames.back();
		uint32_t nesting = 1;
		Statement statement;
		while (frame.Index < frame.Lines->size())
		{
			const SourceLine& source = (*frame.Lines)[frame.Index++];
			std::string_view line = source.Text;
			if (!line.empty() && line[0] != '*')
			{
				line = line.substr(0, FindCommentStart(line));
				// Parsing must not report anything: the body is not being executed.
				m_Quiet = true;
				bool parsed = ParseStatement(line, statement);
				m_Quiet = false;
				if (parsed && !statement.Mnemonic.empty())
				{
					const DirectiveInfo* directive = FindDirective(statement.Base);
					if (directive != nullptr && directive->Id == open)
						nesting++;
					else if (directive != nullptr && directive->Id == close && --nesting == 0)
						return true;
				}
			}
			lines.push_back(source);
		}
		return false;
	}

	void AssemblerCore::DirectiveMacro(const Statement& statement)
	{
		// Both "name macro [parameters]" and "macro name[,parameters]" are accepted.
		std::vector<std::string> parameters;
		SplitMacroArguments(statement.OperandField, parameters);
		std::string name(statement.Label);
		if (name.empty())
		{
			if (parameters.empty())
			{
				Error("macro needs a name");
				parameters.emplace_back("?");
			}
			name = parameters.front();
			parameters.erase(parameters.begin());
		}
		for (std::string& parameter : parameters)
		{
			// Old-style comments after the parameter list end at the first blank.
			size_t blank = parameter.find_first_of(" \t");
			if (blank != std::string::npos)
				parameter.resize(blank);
			if (!parameter.empty() && parameter[0] == '\\')
				parameter.erase(0, 1);
		}
		std::erase_if(parameters, [](const std::string& parameter) { return parameter.empty(); });

		uint32_t startFile = m_CurrentFile;
		uint32_t startLine = m_CurrentLine;
		Ref<SourceLines> body = CreateRef<SourceLines>();
		if (!CollectBlock(Directive::Macro, Directive::EndMacro, *body))
		{
			ReportAt(DiagnosticSeverity::Error, startFile, startLine, std::format("macro '{}' has no ENDM", name));
			return;
		}
		if (!IsValidSymbolName(name) || name[0] == '.' || name[0] == '@')
		{
			Error(std::format("invalid macro name '{}'", name));
			return;
		}

		Ref<Macro> macro = CreateRef<Macro>();
		macro->Name = name;
		macro->Parameters = std::move(parameters);
		macro->Body = std::move(body);
		m_Macros[ToLower(name)] = std::move(macro);
	}

	void AssemblerCore::InvokeMacro(const Ref<const Macro>& macro, const Statement& statement)
	{
		uint32_t depth = 0;
		for (const Frame& frame : m_Frames)
			depth += frame.Kind == FrameKind::Macro ? 1 : 0;
		if (depth >= m_Options.MaxMacroDepth)
		{
			Error(std::format("macro '{}' is nested more than {} deep (does it invoke itself?)", macro->Name, m_Options.MaxMacroDepth));
			return;
		}

		Frame frame;
		frame.Kind = FrameKind::Macro;
		frame.Definition = macro;
		frame.Lines = macro->Body;
		frame.ConditionalDepth = m_Conditionals.size();
		SplitMacroArguments(statement.OperandField, frame.Arguments);
		if (statement.Size != 0)
			frame.SizeArgument = std::string(1, statement.Size);
		frame.UniqueId = ++m_MacroInvocations;
		frame.InvokeFile = m_CurrentFile;
		frame.InvokeLine = m_CurrentLine;
		m_Frames.push_back(std::move(frame));
	}

	bool AssemblerCore::SubstituteMacroArguments(const std::string& text, const Frame& frame, std::string& output)
	{
		output.clear();
		const std::vector<std::string>& parameters = frame.Definition->Parameters;
		size_t size = text.size();
		for (size_t index = 0; index < size; index++)
		{
			char c = text[index];
			if (c != '\\' || index + 1 >= size)
			{
				output.push_back(c);
				continue;
			}

			char next = text[index + 1];
			if (next == '@')
			{
				// A suffix that is different for every macro invocation, for labels inside the body.
				output += std::format("_{}", frame.UniqueId);
				index++;
			}
			else if (IsDigit(next))
			{
				// \0 is the size suffix of the invocation; \1-\31 are arguments (two digits are taken when present).
				uint32_t number = static_cast<uint32_t>(next - '0');
				size_t consumed = 1;
				if (number != 0 && index + 2 < size && IsDigit(text[index + 2]) && number * 10 + static_cast<uint32_t>(text[index + 2] - '0') <= 31)
				{
					number = number * 10 + static_cast<uint32_t>(text[index + 2] - '0');
					consumed = 2;
				}
				if (number == 0)
					output += frame.SizeArgument;
				else if (number <= frame.Arguments.size())
					output += frame.Arguments[number - 1];
				index += consumed;
			}
			else if (next == '#' || next == '$')
			{
				// \# alone is the argument count; \#symbol and \$symbol insert a symbol's value as decimal or hex text.
				size_t end = index + 2;
				while (end < size && IsIdentifierChar(text[end]))
					end++;
				std::string_view symbol = std::string_view(text).substr(index + 2, end - index - 2);
				const SymbolEntry* entry = symbol.empty() ? nullptr : FindDefinedSymbol(symbol);
				if (symbol.empty() && next == '#')
				{
					output += std::format("{}", frame.Arguments.size());
					index++;
				}
				else if (entry != nullptr)
				{
					output += next == '#' ? std::format("{}", entry->Value) : std::format("{:X}", static_cast<uint64_t>(entry->Value));
					index = end - 1;
				}
				else
					output.push_back(c);
			}
			else if (IsAlpha(next) || next == '_')
			{
				size_t end = index + 1;
				while (end < size && (IsAlphaNumeric(text[end]) || text[end] == '_'))
					end++;
				std::string_view name = std::string_view(text).substr(index + 1, end - index - 1);
				bool replaced = false;
				for (size_t parameter = 0; parameter < parameters.size(); parameter++)
				{
					bool matches = m_Options.CaseSensitiveSymbols ? name == parameters[parameter] : EqualsIgnoreCase(name, parameters[parameter]);
					if (matches)
					{
						if (parameter < frame.Arguments.size())
							output += frame.Arguments[parameter];
						index = end - 1;
						replaced = true;
						break;
					}
				}
				if (!replaced)
					output.push_back(c);
			}
			else
				output.push_back(c);

			if (output.size() > m_Options.MaxLineLength)
			{
				Error(std::format("a line grew beyond {} characters while expanding macro '{}'", m_Options.MaxLineLength, frame.Definition->Name));
				return false;
			}
		}
		return true;
	}

	void AssemblerCore::DirectiveRepeat(const Statement& statement)
	{
		uint32_t startFile = m_CurrentFile;
		uint32_t startLine = m_CurrentLine;
		int64_t count = 0;
		bool valid = EvaluateSingleOperand(statement, "a count", count);

		Ref<SourceLines> body = CreateRef<SourceLines>();
		if (!CollectBlock(Directive::Repeat, Directive::EndRepeat, *body))
		{
			ReportAt(DiagnosticSeverity::Error, startFile, startLine, "REPT without ENDR");
			return;
		}
		if (!valid || count <= 0 || body->empty())
			return;
		if (count > m_Options.MaxRepeatCount)
		{
			Error(std::format("repeat count {} is larger than the maximum of {}", count, m_Options.MaxRepeatCount));
			return;
		}

		Frame frame;
		frame.Kind = FrameKind::Repeat;
		frame.Lines = std::move(body);
		frame.ConditionalDepth = m_Conditionals.size();
		frame.Remaining = static_cast<uint64_t>(count - 1);
		m_Frames.push_back(std::move(frame));
	}

	void AssemblerCore::DirectiveWhile(const Statement& statement)
	{
		uint32_t startFile = m_CurrentFile;
		uint32_t startLine = m_CurrentLine;
		std::string condition(statement.OperandField);
		int64_t value = 0;
		bool valid = EvaluateSingleOperand(statement, "a condition", value);

		Ref<SourceLines> body = CreateRef<SourceLines>();
		if (!CollectBlock(Directive::While, Directive::EndWhile, *body))
		{
			ReportAt(DiagnosticSeverity::Error, startFile, startLine, "WHILE without ENDW");
			return;
		}
		if (!valid || value == 0 || body->empty())
			return;

		Frame frame;
		frame.Kind = FrameKind::While;
		frame.Lines = std::move(body);
		frame.ConditionalDepth = m_Conditionals.size();
		SplitOperands(condition, true, m_Operands);
		frame.Condition = std::string(m_Operands.empty() ? std::string_view() : m_Operands[0]);
		m_Frames.push_back(std::move(frame));
	}

	bool AssemblerCore::EvaluateCondition(const DirectiveInfo& info, const Statement& statement)
	{
		switch (info.Id)
		{
			case Directive::IfDefined:
			case Directive::IfNotDefined:
			{
				std::string_view name = statement.OperandField.substr(0, statement.OperandField.find_first_of(" \t"));
				if (name.empty())
				{
					Error(std::format("{} needs a symbol name", ToLower(statement.Mnemonic)));
					return false;
				}
				bool defined = FindDefinedSymbol(name) != nullptr;
				return info.Id == Directive::IfDefined ? defined : !defined;
			}
			case Directive::IfStringEqual:
			case Directive::IfStringNotEqual:
			{
				std::vector<std::string> strings;
				SplitMacroArguments(statement.OperandField, strings);
				if (strings.size() != 2)
				{
					Error(std::format("{} needs two strings", ToLower(statement.Mnemonic)));
					return false;
				}
				bool equal = Unquote(strings[0]) == Unquote(strings[1]);
				return info.Id == Directive::IfStringEqual ? equal : !equal;
			}
			case Directive::IfBlank:
			case Directive::IfNotBlank:
			{
				bool blank = Unquote(statement.OperandField).empty();
				return info.Id == Directive::IfBlank ? blank : !blank;
			}
			default:
				break;
		}

		int64_t value = 0;
		if (!EvaluateSingleOperand(statement, "a condition", value))
			return false;
		switch (info.Id)
		{
			case Directive::IfEq: return value == 0;
			case Directive::IfGt: return value > 0;
			case Directive::IfGe: return value >= 0;
			case Directive::IfLt: return value < 0;
			case Directive::IfLe: return value <= 0;
			default: return value != 0;
		}
	}

	void AssemblerCore::DirectiveIf(const DirectiveInfo& info, const Statement& statement, bool parentActive)
	{
		Conditional conditional;
		conditional.ParentActive = parentActive;
		conditional.FileIndex = m_CurrentFile;
		conditional.Line = m_CurrentLine;
		// The condition of a block that is being skipped is not evaluated: it may use symbols that only exist
		// when the enclosing block is assembled.
		bool condition = parentActive && EvaluateCondition(info, statement);
		conditional.Active = condition;
		conditional.Taken = condition;
		m_Conditionals.push_back(conditional);
	}

	void AssemblerCore::DirectiveElse(const Statement& statement, bool isElseIf)
	{
		size_t floor = m_Frames.empty() ? 0 : m_Frames.back().ConditionalDepth;
		if (m_Conditionals.size() <= floor)
		{
			Error(std::format("{} without IF", isElseIf ? "ELSEIF" : "ELSE"));
			return;
		}
		Conditional& conditional = m_Conditionals.back();
		if (conditional.SeenElse)
		{
			if (conditional.ParentActive)
				Error(std::format("{} after ELSE", isElseIf ? "ELSEIF" : "ELSE"));
			conditional.Active = false;
			return;
		}
		if (!isElseIf)
		{
			conditional.SeenElse = true;
			conditional.Active = conditional.ParentActive && !conditional.Taken;
			conditional.Taken = true;
			return;
		}
		if (!conditional.ParentActive || conditional.Taken)
		{
			conditional.Active = false;
			return;
		}
		// The ELSEIF line was read while the block was inactive, so macro arguments have not been substituted yet.
		std::string substituted;
		Statement substitutedStatement = statement;
		DirectiveInfo info{ Directive::If, 0 };
		conditional.Active = true;
		bool condition = false;
		if (const Frame* macroFrame = NearestMacroFrame(); macroFrame != nullptr && statement.OperandField.find('\\') != std::string_view::npos)
		{
			std::string field(statement.OperandField);
			if (SubstituteMacroArguments(field, *macroFrame, substituted))
			{
				substitutedStatement.OperandField = substituted;
				condition = EvaluateCondition(info, substitutedStatement);
			}
		}
		else
			condition = EvaluateCondition(info, statement);
		m_Conditionals.back().Active = condition;
		m_Conditionals.back().Taken = condition;
	}

	void AssemblerCore::DirectiveEndIf()
	{
		size_t floor = m_Frames.empty() ? 0 : m_Frames.back().ConditionalDepth;
		if (m_Conditionals.size() <= floor)
		{
			Error("ENDIF without IF");
			return;
		}
		m_Conditionals.pop_back();
	}

	// ---------------------------------------------------------------------------------------------------
	// Options and messages
	// ---------------------------------------------------------------------------------------------------

	void AssemblerCore::DirectiveOpt(const Statement& statement)
	{
		SplitOperands(statement.OperandField, true, m_Operands);
		for (std::string_view operand : m_Operands)
		{
			std::string option = ToLower(operand);
			if (option.size() < 2)
				continue;
			char last = option.back();
			if (last != '+' && last != '-')
				continue;
			bool enabled = last == '+';
			option.pop_back();
			if (option == "ow")
				m_Settings.OptimizeAbsoluteShort = enabled;
			else if (option == "os")
				m_Settings.OptimizeBackwardBranches = enabled;
			else if (option == "oz")
				m_Settings.OptimizeZeroDisplacement = enabled;
			else if (option == "omq")
				m_Settings.OptimizeMoveQuick = enabled;
			else if (option == "oaq")
				m_Settings.OptimizeAddQuick = enabled;
			else if (option == "osq")
				m_Settings.OptimizeSubQuick = enabled;
			else if (option == "ae")
				m_Settings.AutoEven = enabled;
			else if (option == "w")
				m_Settings.EnableWarnings = enabled;
			// Every other switch (listing, debug information, case, white space, local label character) has no
			// effect on the output of this assembler.
		}
	}

	void AssemblerCore::DirectiveInform(const Statement& statement)
	{
		SplitOperands(statement.OperandField, true, m_Operands);
		if (m_Operands.size() < 2)
		{
			Error("inform needs a severity and a message");
			return;
		}
		std::vector<std::string_view> operands = m_Operands;
		int64_t severity = 0;
		if (!EvaluateOperand(operands[0], severity))
			return;

		// %d, %h and %s in the message take the following operands in turn.
		std::string format = Unquote(operands[1]);
		std::string message;
		size_t argument = 2;
		for (size_t index = 0; index < format.size(); index++)
		{
			char specifier = index + 1 < format.size() ? ToLower(format[index + 1]) : '\0';
			if (format[index] != '%' || (specifier != 'd' && specifier != 'h' && specifier != 's') || argument >= operands.size())
			{
				message.push_back(format[index]);
				continue;
			}
			std::string_view text = operands[argument++];
			index++;
			std::string characters;
			if (specifier == 's' && ParseStringLiteral(text, characters))
			{
				message += characters;
				continue;
			}
			int64_t value = 0;
			if (EvaluateOperand(text, value))
				message += specifier == 'h' ? std::format("{:X}", static_cast<uint64_t>(value)) : std::format("{}", value);
		}

		if (message.empty())
			message = "(empty message)";
		if (severity <= 0)
			Note(std::move(message));
		else if (severity == 1)
			Warning(std::move(message));
		else if (severity == 2)
			Error(std::move(message));
		else
			Fatal(std::move(message));
	}

	void AssemblerCore::DirectiveMessage(const Statement& statement, DiagnosticSeverity severity)
	{
		std::string_view field = statement.OperandField;
		std::string characters;
		std::string message;
		if (ParseStringLiteral(field, characters))
			message = characters;
		else if (field.empty())
			message = severity == DiagnosticSeverity::Error ? "FAIL directive" : "(empty message)";
		else if (EqualsIgnoreCase(statement.Base, "printv"))
		{
			int64_t value = 0;
			if (!EvaluateSingleOperand(statement, "a value", value))
				return;
			message = std::format("{} (${:X})", value, static_cast<uint64_t>(value));
		}
		else
			message = std::string(field);
		if (message.empty())
			message = "(empty message)";
		Report(severity, std::move(message));
	}

	// ---------------------------------------------------------------------------------------------------
	// Output
	// ---------------------------------------------------------------------------------------------------

	void AssemblerCore::WriteImage(int64_t address, uint8_t value)
	{
		int64_t limit = m_Options.MaxOutputSize;
		if (m_Image.empty())
			m_ImageBase = address;
		if (address < m_ImageBase)
		{
			int64_t growth = m_ImageBase - address;
			if (growth + static_cast<int64_t>(m_Image.size()) > limit)
			{
				Fatal(std::format("the output spans more than the maximum of {} bytes", limit));
				return;
			}
			m_Image.insert(m_Image.begin(), static_cast<size_t>(growth), m_Options.FillByte);
			m_ImageBase = address;
		}
		int64_t offset = address - m_ImageBase;
		if (offset >= static_cast<int64_t>(m_Image.size()))
		{
			if (offset + 1 > limit)
			{
				Fatal(std::format("the output spans more than the maximum of {} bytes", limit));
				return;
			}
			m_Image.resize(static_cast<size_t>(offset) + 1, m_Options.FillByte);
		}
		m_Image[static_cast<size_t>(offset)] = value;
	}

	void AssemblerCore::EmitByte(uint8_t value)
	{
		if (m_Fatal)
			return;
		if (m_Location < 0 || m_Location > c_MaxAddress)
		{
			if (!m_AddressErrorReported)
				Error("output position is outside the 32-bit address space");
			m_AddressErrorReported = true;
			m_Location++;
			return;
		}

		int64_t programCounter = ProgramCounter();
		if (m_RunLength == 0)
			m_RunStart = programCounter;
		else if (programCounter != m_RunStart + m_RunLength)
		{
			FlushSourceMap();
			m_RunStart = programCounter;
		}
		m_RunLength++;

		WriteImage(m_Location, value);
		m_Location++;
	}

	void AssemblerCore::EmitValue(int64_t value, uint32_t size)
	{
		uint64_t bits = static_cast<uint64_t>(value);
		for (uint32_t index = 0; index < size; index++)
		{
			uint32_t shift = m_Traits.BigEndian ? (size - 1 - index) * 8 : index * 8;
			EmitByte(static_cast<uint8_t>(bits >> shift));
		}
	}

	void AssemblerCore::EmitFill(int64_t count, uint8_t value)
	{
		for (int64_t index = 0; index < count && !m_Fatal; index++)
			EmitByte(value);
	}

	void AssemblerCore::AlignTo(int64_t multiple, int64_t offset)
	{
		int64_t remainder = (ProgramCounter() - offset) % multiple;
		if (remainder < 0)
			remainder += multiple;
		if (remainder != 0)
			EmitFill(multiple - remainder, 0);
		m_StatementCounter = ProgramCounter();
	}

	void AssemblerCore::AutoEven()
	{
		if ((ProgramCounter() & 1) != 0)
			EmitByte(0);
		m_StatementCounter = ProgramCounter();
	}

	void AssemblerCore::FlushSourceMap()
	{
		if (m_RunLength == 0)
			return;
		uint32_t address = static_cast<uint32_t>(m_RunStart);
		const std::string& file = m_FileNames[m_CurrentFile];
		if (!m_SourceMap.empty())
		{
			SourceMapEntry& last = m_SourceMap.back();
			if (last.Line == m_CurrentLine && last.Address + last.Length == address && last.File == file)
			{
				last.Length += m_RunLength;
				m_RunLength = 0;
				return;
			}
		}
		m_SourceMap.push_back({ address, m_RunLength, file, m_CurrentLine });
		m_RunLength = 0;
	}

	// ---------------------------------------------------------------------------------------------------
	// Diagnostics
	// ---------------------------------------------------------------------------------------------------

	void AssemblerCore::ReportAt(DiagnosticSeverity severity, uint32_t fileIndex, uint32_t line, std::string message)
	{
		if (m_Fatal || m_Quiet)
			return;
		if (severity == DiagnosticSeverity::Warning && !m_Settings.EnableWarnings)
			return;
		std::string file = fileIndex < m_FileNames.size() ? m_FileNames[fileIndex] : std::string();
		m_Diagnostics.push_back({ severity, std::move(file), line, std::move(message) });
		if (severity == DiagnosticSeverity::Error && ++m_ErrorCount >= m_Options.MaxErrors)
		{
			m_Diagnostics.push_back({ DiagnosticSeverity::Error, m_Diagnostics.back().File, line, std::format("{} errors; assembly stopped", m_ErrorCount) });
			m_Fatal = true;
		}
	}

	void AssemblerCore::Report(DiagnosticSeverity severity, std::string message)
	{
		// Name the macro and the place it was invoked from: the line number alone points into the macro body.
		for (auto frame = m_Frames.rbegin(); frame != m_Frames.rend(); ++frame)
		{
			if (frame->Kind == FrameKind::File)
				break;
			if (frame->Kind == FrameKind::Macro)
			{
				message += std::format(" (in macro '{}' invoked at {}:{})", frame->Definition->Name,
					frame->InvokeFile < m_FileNames.size() ? m_FileNames[frame->InvokeFile] : std::string(), frame->InvokeLine);
				break;
			}
		}
		ReportAt(severity, m_CurrentFile, m_CurrentLine, std::move(message));
	}

	void AssemblerCore::Fatal(std::string message)
	{
		Report(DiagnosticSeverity::Error, std::move(message));
		m_Fatal = true;
	}

	void AssemblerCore::Error(std::string message)
	{
		Report(DiagnosticSeverity::Error, std::move(message));
	}

	void AssemblerCore::Warning(std::string message)
	{
		Report(DiagnosticSeverity::Warning, std::move(message));
	}

	void AssemblerCore::Note(std::string message)
	{
		Report(DiagnosticSeverity::Note, std::move(message));
	}

	void AssemblerCore::ValueError(const ExpressionValue& value, std::string message)
	{
		if (value.Known || m_Pass > 1)
			Error(std::move(message));
	}

	void AssemblerCore::ValueWarning(const ExpressionValue& value, std::string message)
	{
		if (value.Known || m_Pass > 1)
			Warning(std::move(message));
	}

}
