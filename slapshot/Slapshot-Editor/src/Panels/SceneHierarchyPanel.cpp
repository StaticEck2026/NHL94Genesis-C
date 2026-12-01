#include "Panels/SceneHierarchyPanel.h"

#include <imgui.h>

namespace Slapshot {

	void SceneHierarchyPanel::OnImGuiRender()
	{
		ImGui::Begin("Scene Hierarchy");

		Scene& scene = *m_Context.GetActiveScene();
		Entity selected = m_Context.GetSelectedEntity();
		Entity toDelete, toDuplicate;

		for (Entity entity : scene.GetAllEntities())
		{
			ImGui::PushID(static_cast<int>(entity.GetHandle()));
			if (ImGui::Selectable(entity.GetName().c_str(), entity == selected))
				m_Context.SetSelectedEntity(entity);
			if (ImGui::BeginPopupContextItem())
			{
				if (ImGui::MenuItem("Duplicate"))
					toDuplicate = entity;
				if (ImGui::MenuItem("Delete"))
					toDelete = entity;
				ImGui::EndPopup();
			}
			ImGui::PopID();
		}

		// Clicking empty space clears the selection.
		if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered())
			m_Context.SetSelectedEntity({});

		if (ImGui::BeginPopupContextWindow(nullptr, ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
		{
			if (ImGui::MenuItem("Create Empty Entity"))
				m_Context.SetSelectedEntity(scene.CreateEntity("Empty Entity"));
			if (ImGui::MenuItem("Create Sprite"))
			{
				Entity entity = scene.CreateEntity("Sprite");
				entity.AddComponent<SpriteRendererComponent>();
				m_Context.SetSelectedEntity(entity);
			}
			if (ImGui::MenuItem("Create Camera"))
			{
				Entity entity = scene.CreateEntity("Camera");
				entity.AddComponent<CameraComponent>();
				m_Context.SetSelectedEntity(entity);
			}
			if (ImGui::MenuItem("Create Mega Drive"))
			{
				Entity entity = scene.CreateEntity("Mega Drive");
				entity.GetComponent<TransformComponent>().Scale = { 3.2f, 2.24f, 1.0f };
				entity.AddComponent<MegaDriveComponent>();
				m_Context.SetSelectedEntity(entity);
			}
			ImGui::EndPopup();
		}

		if (toDuplicate)
			m_Context.SetSelectedEntity(scene.DuplicateEntity(toDuplicate));
		if (toDelete)
		{
			if (toDelete == selected)
				m_Context.SetSelectedEntity({});
			scene.DestroyEntity(toDelete);
		}

		ImGui::End();
	}

}
