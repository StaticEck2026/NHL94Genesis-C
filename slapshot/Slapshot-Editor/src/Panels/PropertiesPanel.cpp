#include "Panels/PropertiesPanel.h"

#include "Panels/EditorUI.h"
#include "Slapshot/Scene/ComponentRegistry.h"

#include <imgui.h>
#include <imgui_stdlib.h>

namespace Slapshot {

	void PropertiesPanel::OnImGuiRender()
	{
		ImGui::Begin("Properties");

		Entity entity = m_Context.GetSelectedEntity();
		if (!entity)
		{
			UI::HelpText("Select an entity in the Scene Hierarchy or the viewport.");
			ImGui::End();
			return;
		}

		std::string& tag = entity.GetComponent<TagComponent>().Tag;
		ImGui::InputText("Name", &tag);
		ImGui::TextDisabled("ID %llu", static_cast<unsigned long long>(static_cast<uint64_t>(entity.GetUUID())));

		if (ImGui::Button("Add Component"))
			ImGui::OpenPopup("AddComponent");
		if (ImGui::BeginPopup("AddComponent"))
		{
			for (const ComponentInfo& info : ComponentRegistry::GetAll())
			{
				if (!info.Has(entity) && ImGui::MenuItem(info.Name))
					info.Add(entity);
			}
			ImGui::EndPopup();
		}

		for (const ComponentInfo& info : ComponentRegistry::GetAll())
		{
			if (!info.Has(entity))
				continue;

			ImGui::PushID(info.Name);
			bool open = ImGui::CollapsingHeader(info.Name, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
			bool removable = std::string_view(info.Name) != "Transform";
			bool remove = false;
			if (removable && ImGui::BeginPopupContextItem())
			{
				remove = ImGui::MenuItem("Remove Component");
				ImGui::EndPopup();
			}

			if (open)
			{
				nlohmann::json fields = info.Serialize(entity);
				if (UI::EditJson(info.Name, fields))
				{
					std::string error;
					if (info.Deserialize(entity, fields, error))
					{
						m_Error.clear();
					}
					else
					{
						m_Error = error;
						m_ErrorComponent = info.Name;
					}
				}
				if (!m_Error.empty() && m_ErrorComponent == info.Name)
					UI::ErrorText(m_Error);

				// Live state that is not part of the component's fields.
				if (auto* megaDrive = entity.TryGetComponent<MegaDriveComponent>(); megaDrive && std::string_view(info.Name) == "MegaDrive")
				{
					if (!megaDrive->Error.empty())
						UI::ErrorText(megaDrive->Error);
					else if (megaDrive->Runtime)
						ImGui::TextDisabled("Running (see the Mega Drive panel)");
					else
						UI::HelpText("The module starts when the scene plays.");
				}
			}
			ImGui::PopID();

			if (remove)
				info.Remove(entity);
		}

		ImGui::End();
	}

}
