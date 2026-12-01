#pragma once

#include "Slapshot/MegaDrive/Assembler/AssemblerTypes.h"

#include <filesystem>
#include <string_view>

namespace Slapshot::MegaDrive {

	// Macro assembler for the Zilog Z80 (Zilog syntax), used for Mega Drive sound drivers. Shares labels,
	// expressions, macros, conditionals, includes and data directives with M68000Assembler; "$" is the
	// location counter, words are little-endian, and directives may be written with a leading dot.
	class Z80Assembler
	{
	public:
		[[nodiscard]] AssemblyResult AssembleFile(const std::filesystem::path& path, const AssemblerOptions& options = {}) const;
		[[nodiscard]] AssemblyResult AssembleSource(std::string_view source, std::string_view sourceName, const AssemblerOptions& options = {}) const;
	};

}
