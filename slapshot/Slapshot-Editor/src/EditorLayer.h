#pragma once

#include "AgentProtocol.h"
#include "EditorContext.h"
#include "ImGui/ImGuiLayer.h"
#include "Panels/ConsolePanel.h"
#include "Panels/ContentBrowserPanel.h"
#include "Panels/MegaDrivePanel.h"
#include "Panels/PropertiesPanel.h"
#include "Panels/SceneHierarchyPanel.h"
#include "Panels/SceneSettingsPanel.h"
#include "Panels/TilemapPanel.h"
#include "Panels/ViewportPanel.h"
#include "Slapshot/Core/Layer.h"

#include <string>

namespace Slapshot {

	class EditorLayer : public Layer
	{
	public:
		explicit EditorLayer(ImGuiLayer& imgui);
		~EditorLayer() override = default;

		void OnAttach() override;
		void OnDetach() override;
		void OnUpdate(Timestep ts) override;
		void OnEvent(Event& e) override;

		EditorContext& GetContext() { return m_Context; }
		AgentProtocol& GetProtocol() { return m_Protocol; }
	private:
		void DrawUI();
		void DrawMenuBar();
		void DrawDialogs();
		void HandleShortcuts();
		void LayoutWindows();
		void SetStatus(const std::string& text, bool error = false);
	private:
		ImGuiLayer& m_ImGui;
		EditorContext m_Context;
		AgentProtocol m_Protocol;

		SceneHierarchyPanel m_Hierarchy;
		PropertiesPanel m_Properties;
		ContentBrowserPanel m_ContentBrowser;
		ConsolePanel m_Console;
		TilemapPanel m_Tilemap;
		ViewportPanel m_Viewport;
		MegaDrivePanel m_MegaDrive;
		SceneSettingsPanel m_SceneSettings;

		enum class Dialog : uint8_t
		{
			None, NewProject, OpenProject, OpenScene, SaveSceneAs, Export
		};
		Dialog m_Dialog = Dialog::None;
		std::string m_DialogPath;
		std::string m_DialogName;
		std::string m_Status;
		bool m_StatusIsError = false;
		ImVec2 m_LastDisplaySize{ 0.0f, 0.0f };
	};

}
