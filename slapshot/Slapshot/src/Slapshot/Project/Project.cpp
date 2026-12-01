#include "Slapshot/Core/JsonUtils.h"
#include "Slapshot/Project/Project.h"

#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/Project/AssetManager.h"

#include <nlohmann/json.hpp>

namespace Slapshot {

	void Project::SetActive(const Ref<Project>& project)
	{
		if (s_ActiveProject == project)
			return;
		s_ActiveProject = project;
		// Cached assets belong to the previous project's directory.
		AssetManager::Clear();
	}

	Ref<Project> Project::New(const std::filesystem::path& directory, const std::string& name)
	{
		Ref<Project> project = CreateRef<Project>();
		project->m_Config.Name = name;
		project->m_ProjectDirectory = std::filesystem::absolute(directory);
		project->m_ProjectFile = project->m_ProjectDirectory / (name + FileExtension);
		SetActive(project);
		return project;
	}

	Ref<Project> Project::Load(const std::filesystem::path& path)
	{
		auto text = FileSystem::ReadText(path);
		if (!text)
		{
			SS_CORE_ERROR("Could not read project file '{}'", path.string());
			return nullptr;
		}

		nlohmann::json json = nlohmann::json::parse(*text, nullptr, false);
		if (json.is_discarded() || !json.is_object() || !json.contains("Project") || !json["Project"].is_object())
		{
			SS_CORE_ERROR("'{}' is not a Slapshot project file", path.string());
			return nullptr;
		}

		const nlohmann::json& node = json["Project"];
		Ref<Project> project = CreateRef<Project>();
		ProjectConfig& config = project->m_Config;
		if (node.contains("Name") && node["Name"].is_string())
			config.Name = node["Name"].get<std::string>();
		if (node.contains("StartScene") && node["StartScene"].is_string())
			config.StartScene = node["StartScene"].get<std::string>();
		if (node.contains("AssetDirectory") && node["AssetDirectory"].is_string())
			config.AssetDirectory = node["AssetDirectory"].get<std::string>();
		if (auto width = node.contains("WindowWidth") ? GetNonNegativeInteger(node["WindowWidth"]) : std::nullopt)
			config.WindowWidth = static_cast<uint32_t>(std::clamp<uint64_t>(*width, 64, 16384));
		if (auto height = node.contains("WindowHeight") ? GetNonNegativeInteger(node["WindowHeight"]) : std::nullopt)
			config.WindowHeight = static_cast<uint32_t>(std::clamp<uint64_t>(*height, 64, 16384));
		if (node.contains("VSync") && node["VSync"].is_boolean())
			config.VSync = node["VSync"].get<bool>();

		project->m_ProjectFile = std::filesystem::absolute(path);
		project->m_ProjectDirectory = project->m_ProjectFile.parent_path();

		// The asset directory must stay inside the project so a project file cannot point the
		// engine at arbitrary locations on disk.
		if (config.AssetDirectory.is_absolute() || !FileSystem::IsInside(project->m_ProjectDirectory / config.AssetDirectory, project->m_ProjectDirectory))
		{
			SS_CORE_ERROR("Project '{}': AssetDirectory must be a path inside the project folder", path.string());
			return nullptr;
		}

		SetActive(project);
		return project;
	}

	bool Project::SaveActive(const std::filesystem::path& path)
	{
		if (!s_ActiveProject)
			return false;

		const ProjectConfig& config = s_ActiveProject->m_Config;
		nlohmann::json node;
		node["Name"] = config.Name;
		node["StartScene"] = config.StartScene.generic_string();
		node["AssetDirectory"] = config.AssetDirectory.generic_string();
		node["WindowWidth"] = config.WindowWidth;
		node["WindowHeight"] = config.WindowHeight;
		node["VSync"] = config.VSync;

		nlohmann::json json;
		json["Project"] = std::move(node);
		if (!FileSystem::WriteText(path, json.dump(1, '\t')))
		{
			SS_CORE_ERROR("Could not write project file '{}'", path.string());
			return false;
		}

		s_ActiveProject->m_ProjectFile = std::filesystem::absolute(path);
		s_ActiveProject->m_ProjectDirectory = s_ActiveProject->m_ProjectFile.parent_path();
		return true;
	}

}
