#pragma once

#include "Slapshot/MegaDrive/Assembler/AssemblerTypes.h"

#include <filesystem>
#include <string_view>

namespace Slapshot::MegaDrive {

	// Macro assembler for the Motorola 68000 in Motorola syntax, compatible with the dialects Mega Drive
	// projects are written in (asm68k / SNASM68K and vasm's "mot" syntax). Produces a flat binary image,
	// a symbol table and an address-to-source map. Stateless: every call is independent and never throws
	// on bad source; problems come back in AssemblyResult::Diagnostics.
	class M68000Assembler
	{
	public:
		[[nodiscard]] AssemblyResult AssembleFile(const std::filesystem::path& path, const AssemblerOptions& options = {}) const;
		[[nodiscard]] AssemblyResult AssembleSource(std::string_view source, std::string_view sourceName, const AssemblerOptions& options = {}) const;
	};

}
