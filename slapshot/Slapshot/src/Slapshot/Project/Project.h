#pragma once

#include "Slapshot/Core/Base.h"

#include <filesystem>
#include <string>

namespace Slapshot {

	struct ProjectConfig
	{
		std::string Name = "Untitled";

		// Relative to the asset directory.
		std::filesystem::path StartScene;
		// Relative to the project file's directory.
		std::filesystem::path AssetDirectory = "Assets";

		uint32_t WindowWidth = 1280;
		uint32_t WindowHeight = 720;
		bool VSync = true;
	};

	// A game project: a folder with a `.ssproj` file and an asset directory. One project is
	// active at a time; asset paths in scenes are resolved against it.
	class Project
	{
	public:
		static constexpr const char* FileExtension = ".ssproj";

		static const std::filesystem::path& GetProjectDirectory()
		{
			SS_CORE_ASSERT(s_ActiveProject);
			return s_ActiveProject->m_ProjectDirectory;
		}

		static std::filesystem::path GetAssetDirectory()
		{
			SS_CORE_ASSERT(s_ActiveProject);
			return GetProjectDirectory() / s_ActiveProject->m_Config.AssetDirectory;
		}

		static std::filesystem::path GetAssetFileSystemPath(const std::filesystem::path& path)
		{
			SS_CORE_ASSERT(s_ActiveProject);
			return GetAssetDirectory() / path;
		}

		ProjectConfig& GetConfig() { return m_Config; }
		const std::filesystem::path& GetDirectory() const { return m_ProjectDirectory; }
		const std::filesystem::path& GetFilePath() const { return m_ProjectFile; }

		static Ref<Project> GetActive() { return s_ActiveProject; }
		static void SetActive(const Ref<Project>& project);

		// Creates an in-memory project rooted at `directory` and makes it active. Nothing is
		// written until SaveActive is called.
		static Ref<Project> New(const std::filesystem::path& directory, const std::string& name);
		// Returns nullptr (and leaves the active project unchanged) when the file is missing or invalid.
		static Ref<Project> Load(const std::filesystem::path& path);
		static bool SaveActive(const std::filesystem::path& path);
	private:
		ProjectConfig m_Config;
		std::filesystem::path m_ProjectDirectory;
		std::filesystem::path m_ProjectFile;

		inline static Ref<Project> s_ActiveProject;
	};

}
