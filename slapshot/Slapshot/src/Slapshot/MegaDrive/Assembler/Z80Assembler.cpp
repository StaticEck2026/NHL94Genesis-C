#include "Slapshot/MegaDrive/Assembler/Z80Assembler.h"

#include "Slapshot/MegaDrive/Assembler/Z80Encoder.h"

namespace Slapshot::MegaDrive {

	AssemblyResult Z80Assembler::AssembleFile(const std::filesystem::path& path, const AssemblerOptions& options) const
	{
		Z80Encoder encoder(options);
		return encoder.AssembleFile(path);
	}

	AssemblyResult Z80Assembler::AssembleSource(std::string_view source, std::string_view sourceName, const AssemblerOptions& options) const
	{
		Z80Encoder encoder(options);
		return encoder.AssembleSource(source, sourceName);
	}

}
