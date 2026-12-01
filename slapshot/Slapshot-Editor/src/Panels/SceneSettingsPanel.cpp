#include "Panels/SceneSettingsPanel.h"

#include "Panels/EditorUI.h"
#include "Slapshot/Renderer/Renderer2D.h"
#include "Slapshot/Scene/SceneSerializer.h"

#include <imgui.h>
#include <imgui_stdlib.h>

namespace Slapshot {

	void SceneSettingsPanel::OnImGuiRender()
	{
		ImGui::Begin("Scene");

		Ref<Scene> scene = m_Context.GetEditorScene();
		std::string name = scene->GetName();
		if (ImGui::InputText("Name", &name, ImGuiInputTextFlags_EnterReturnsTrue))
			scene->SetName(name);

		nlohmann::json settings = SceneSerializer(scene).SerializeToJson()["Settings"];
		if (UI::EditJson("Settings", settings))
		{
			Ref<Scene> probe = CreateRef<Scene>();
			SceneSerializer serializer(probe);
			if (serializer.DeserializeFromJson({ { "Scene", scene->GetName() }, { "Settings", settings } }))
			{
				scene->GetSettings() = probe->GetSettings();
				m_Context.GetActiveScene()->GetSettings() = probe->GetSettings();
				m_Error.clear();
			}
			else
			{
				m_Error = serializer.GetError();
			}
		}
		if (!m_Error.empty())
			UI::ErrorText(m_Error);

		ImGui::Separator();
		Renderer2D::Statistics stats = Renderer2D::GetStats();
		ImGui::Text("Draw calls: %u", stats.DrawCalls);
		ImGui::Text("Quads: %u  Circles: %u  Lines: %u", stats.QuadCount, stats.CircleCount, stats.LineCount);
		ImGui::Text("Frame time: %.2f ms", ImGui::GetIO().DeltaTime * 1000.0f);

		ImGui::End();
	}

}
