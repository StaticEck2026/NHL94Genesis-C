#include "Slapshot/MegaDrive/Assembler/M68000Assembler.h"

#include "Slapshot/MegaDrive/Assembler/M68000Encoder.h"

namespace Slapshot::MegaDrive {

	AssemblyResult M68000Assembler::AssembleFile(const std::filesystem::path& path, const AssemblerOptions& options) const
	{
		M68000Encoder encoder(options);
		return encoder.AssembleFile(path);
	}

	AssemblyResult M68000Assembler::AssembleSource(std::string_view source, std::string_view sourceName, const AssemblerOptions& options) const
	{
		M68000Encoder encoder(options);
		return encoder.AssembleSource(source, sourceName);
	}

}
