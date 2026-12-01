#include "Slapshot/Core/Paths.h"

#include "Slapshot/Core/Base.h"
#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/Core/Process.h"

#include <cstdlib>

namespace Slapshot {

	namespace {

		bool IsResourceDirectory(const std::filesystem::path& path)
		{
			return FileSystem::Exists(path / "MegaDrive" / "C" / "slapshot_md.h");
		}

	}

	std::optional<std::filesystem::path> Paths::GetResourceDirectory()
	{
		if (const char* overridePath = std::getenv("SLAPSHOT_RESOURCES"); overridePath && *overridePath)
		{
			if (IsResourceDirectory(overridePath))
				return std::filesystem::path(overridePath);
		}

		std::filesystem::path executable = Process::GetExecutablePath();
		if (!executable.empty())
		{
			std::filesystem::path directory = executable.parent_path();
			for (const auto& candidate : { directory / ".." / "Resources", directory / "Resources" })
			{
				if (IsResourceDirectory(candidate))
					return std::filesystem::weakly_canonical(candidate);
			}
		}

#ifdef SS_SOURCE_RESOURCES_DIR
		if (IsResourceDirectory(SS_SOURCE_RESOURCES_DIR))
			return std::filesystem::path(SS_SOURCE_RESOURCES_DIR);
#endif
		return std::nullopt;
	}

	std::filesystem::path Paths::GetUserDataDirectory()
	{
		std::filesystem::path directory;
#ifdef SS_PLATFORM_MACOS
		if (const char* home = std::getenv("HOME"))
			directory = std::filesystem::path(home) / "Library" / "Application Support" / "Slapshot";
#else
		if (const char* config = std::getenv("XDG_CONFIG_HOME"); config && *config)
			directory = std::filesystem::path(config) / "slapshot";
		else if (const char* home = std::getenv("HOME"))
			directory = std::filesystem::path(home) / ".config" / "slapshot";
#endif
		if (directory.empty())
			directory = std::filesystem::temp_directory_path() / "slapshot";
		(void)FileSystem::CreateDirectories(directory);
		return directory;
	}

}
