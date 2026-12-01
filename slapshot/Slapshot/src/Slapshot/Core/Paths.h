#pragma once

#include <filesystem>
#include <optional>

namespace Slapshot {

	class Paths
	{
	public:
		// Engine resources (shaders, the Mega Drive C runtime, editor fonts). Looked for, in order:
		// $SLAPSHOT_RESOURCES, the app bundle's Contents/Resources, "Resources" beside the
		// executable, and the source tree the engine was built from.
		static std::optional<std::filesystem::path> GetResourceDirectory();

		// Per-user settings (macOS: ~/Library/Application Support/Slapshot; elsewhere
		// $XDG_CONFIG_HOME/slapshot or ~/.config/slapshot). Created on first use.
		static std::filesystem::path GetUserDataDirectory();
	};

}
