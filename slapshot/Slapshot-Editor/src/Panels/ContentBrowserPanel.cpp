#include "Panels/ContentBrowserPanel.h"

#include "Panels/EditorUI.h"
#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/Project/AssetManager.h"
#include "Slapshot/Project/Project.h"

#include <imgui.h>

#include <algorithm>
#include <vector>

namespace Slapshot {

	void ContentBrowserPanel::AssignToSelection(const std::string& assetPath)
	{
		Entity entity = m_Context.GetSelectedEntity();
		if (!entity)
			return;

		std::string extension = std::filesystem::path(assetPath).extension().string();
		if (extension == ".png" || extension == ".jpg" || extension == ".bmp" || extension == ".tga")
		{
			auto& sprite = entity.HasComponent<SpriteRendererComponent>() ? entity.GetComponent<SpriteRendererComponent>() : entity.AddComponent<SpriteRendererComponent>();
			sprite.TexturePath = assetPath;
			sprite.Texture.reset();
		}
		else if (extension == ".lua")
		{
			auto& script = entity.HasComponent<ScriptComponent>() ? entity.GetComponent<ScriptComponent>() : entity.AddComponent<ScriptComponent>();
			script.ScriptPath = assetPath;
		}
		else if (extension == ".wav" || extension == ".flac" || extension == ".mp3")
		{
			auto& audio = entity.HasComponent<AudioSourceComponent>() ? entity.GetComponent<AudioSourceComponent>() : entity.AddComponent<AudioSourceComponent>();
			audio.ClipPath = assetPath;
			audio.Clip.reset();
		}
		else
		{
			auto& megaDrive = entity.HasComponent<MegaDriveComponent>() ? entity.GetComponent<MegaDriveComponent>() : entity.AddComponent<MegaDriveComponent>();
			megaDrive.ModulePath = assetPath;
			megaDrive.Runtime.reset();
			megaDrive.Error.clear();
		}
	}

	void ContentBrowserPanel::OnImGuiRender()
	{
		ImGui::Begin("Content Browser");

		if (!Project::GetActive())
		{
			UI::HelpText("Open or create a project (File menu) to browse its assets.");
			ImGui::End();
			return;
		}

		std::filesystem::path root = Project::GetAssetDirectory();
		if (m_CurrentDirectory.empty() || !FileSystem::IsInside(m_CurrentDirectory, root) || !FileSystem::IsDirectory(m_CurrentDirectory))
			m_CurrentDirectory = root;

		if (m_CurrentDirectory != root && ImGui::Button("<- Back"))
			m_CurrentDirectory = m_CurrentDirectory.parent_path();
		ImGui::SameLine();
		std::string location = AssetManager::MakeAssetPath(m_CurrentDirectory).value_or("");
		ImGui::TextDisabled("%s", location == "." ? "Assets" : ("Assets/" + location).c_str());

		std::vector<std::filesystem::directory_entry> entries;
		std::error_code error;
		for (const auto& entry : std::filesystem::directory_iterator(m_CurrentDirectory, error))
		{
			if (entry.path().filename() != ".slapshot")
				entries.push_back(entry);
		}
		std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b)
		{
			if (a.is_directory() != b.is_directory())
				return a.is_directory();
			return a.path().filename() < b.path().filename();
		});

		for (const auto& entry : entries)
		{
			std::string name = entry.path().filename().string();
			std::string assetPath = AssetManager::MakeAssetPath(entry.path()).value_or(name);
			ImGui::PushID(name.c_str());

			bool directory = entry.is_directory();
			std::string label = directory ? "[" + name + "]" : name;
			ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
			{
				if (directory)
					m_CurrentDirectory = entry.path();
				else if (entry.path().extension() == ".sscene")
				{
					std::string openError;
					m_Error = m_Context.OpenScene(assetPath, openError) ? std::string() : openError;
				}
			}

			if (!directory && ImGui::BeginPopupContextItem())
			{
				if (ImGui::MenuItem("Assign to Selected Entity", nullptr, false, static_cast<bool>(m_Context.GetSelectedEntity())))
					AssignToSelection(assetPath);
				if (ImGui::MenuItem("Copy Path"))
					ImGui::SetClipboardText(assetPath.c_str());
				ImGui::EndPopup();
			}
			ImGui::PopID();
		}

		if (!m_Error.empty())
			UI::ErrorText(m_Error);

		ImGui::End();
	}

}
