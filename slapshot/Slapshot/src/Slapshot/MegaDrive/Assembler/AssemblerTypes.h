#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Slapshot::MegaDrive {

	enum class DiagnosticSeverity : uint8_t
	{
		Note, Warning, Error
	};

	struct AssemblerDiagnostic
	{
		DiagnosticSeverity Severity = DiagnosticSeverity::Error;
		std::string File;
		uint32_t Line = 0;
		std::string Message;
	};

	struct AssemblerSymbol
	{
		std::string Name;
		int64_t Value = 0;
		// True for address labels, false for equates (equ, =, set, rs).
		bool IsLabel = false;
	};

	// Maps a run of emitted bytes back to the source line that produced it (used by the debugger).
	// Address is the run-time address, so code inside an obj/objend block maps to where it executes.
	struct SourceMapEntry
	{
		uint32_t Address = 0;
		uint32_t Length = 0;
		std::string File;
		uint32_t Line = 0;
	};

	struct AssemblyResult
	{
		bool Success = false;
		// Address of Binary[0].
		uint32_t Origin = 0;
		// Flat image from the lowest to the highest emitted address; gaps are filled with FillByte.
		std::vector<uint8_t> Binary;
		std::vector<AssemblerSymbol> Symbols;
		std::vector<SourceMapEntry> SourceMap;
		std::vector<AssemblerDiagnostic> Diagnostics;
	};

	struct AssemblerOptions
	{
		std::vector<std::filesystem::path> IncludeDirectories;
		// Symbols defined before the first line is read (like SNASM68K's /e NAME=value).
		std::vector<std::pair<std::string, int64_t>> Defines;
		// Virtual file system hook so tests and the editor can assemble in-memory sources.
		// When unset, the real file system is used.
		std::function<std::optional<std::vector<uint8_t>>(const std::filesystem::path&)> ReadFile;

		// Value of bytes between emitted regions (gaps left by org). ds, even, align and cnop always emit zeros.
		uint8_t FillByte = 0x00;
		// Applies to labels, equates and macro parameter names. Mnemonics, directives, registers and macro
		// names are never case sensitive.
		bool CaseSensitiveSymbols = true;

		// Encoding choices. Each has an asm68k / SNASM68K "opt" switch that can change it from inside the source.
		// Absolute addresses without .w/.l become short when the value is already known (defined earlier in the
		// source) and fits a sign-extended word; everything else is long ("opt ow").
		bool OptimizeAbsoluteShort = true;
		// Branches without a size become short when the target is defined earlier in the source and in range;
		// forward branches are always word sized ("opt os").
		bool OptimizeBackwardBranches = true;
		// 0(An) becomes (An) when the displacement is a known zero ("opt oz").
		bool OptimizeZeroDisplacement = false;
		// move.l #imm,Dn becomes moveq when the known value fits ("opt omq").
		bool OptimizeMoveQuick = false;
		// add #imm,<ea> / sub #imm,<ea> (the generic mnemonics only) become addq / subq for known values 1-8
		// ("opt oaq" / "opt osq").
		bool OptimizeAddQuick = false;
		bool OptimizeSubQuick = false;
		// Word and long data and 68000 instructions are aligned to an even address automatically ("opt ae").
		bool AutoEven = false;
		// align N pads to a multiple of N (asm68k). When true, align N pads to a multiple of 2^N (vasm, Devpac).
		bool AlignIsPowerOfTwo = false;
		bool EnableWarnings = true;
		// Value of a true comparison (=, <>, <, >, <=, >=, &&, ||, unary !). asm68k and vasm use -1.
		int64_t ComparisonTrueValue = -1;

		// Limits. Hostile or broken source produces a diagnostic when it hits one; it never hangs or
		// exhausts memory.
		uint32_t MaxOutputSize = 16u * 1024u * 1024u;
		uint32_t MaxMacroDepth = 64;
		uint32_t MaxIncludeDepth = 32;
		uint32_t MaxRepeatCount = 1u << 20;
		// Lines processed per pass, counting macro and repeat expansion.
		uint64_t MaxStatements = 10'000'000;
		uint32_t MaxLineLength = 32768;
		uint32_t MaxPasses = 12;
		// Assembly stops after this many errors.
		uint32_t MaxErrors = 100;
	};

}
