#include "EditorLayer.h"

#include "Exporter.h"
#include "Slapshot/Core/Application.h"
#include "Slapshot/Project/Project.h"
#include "Slapshot/Renderer/RenderCommand.h"

#include <imgui.h>
#include <imgui_stdlib.h>

namespace Slapshot {

	EditorLayer::EditorLayer(ImGuiLayer& imgui)
		: Layer("EditorLayer"), m_ImGui(imgui), m_Protocol(m_Context), m_Hierarchy(m_Context), m_Properties(m_Context),
		  m_ContentBrowser(m_Context), m_Console(m_Context), m_Tilemap(m_Context, imgui), m_Viewport(m_Context, imgui, m_Tilemap.GetBrush()),
		  m_MegaDrive(m_Context, imgui), m_SceneSettings(m_Context)
	{
	}

	void EditorLayer::OnAttach()
	{
		m_Protocol.RegisterCommand("editor.screenshot", "The whole editor window as last drawn (interface included), as a PNG.",
			{ { "path", "file path (absolute, or relative to the asset directory)" } }, [](AgentProtocol::Params& p) -> AgentProtocol::CommandResult
		{
			std::string path = p.String("path");
			if (p.Failed())
				return p.Error();
			Image frame = Application::Get().GetWindow().ReadBackbuffer();
			std::filesystem::path target = std::filesystem::path(path).is_absolute() || !Project::GetActive() ? std::filesystem::path(path) : Project::GetAssetFileSystemPath(path);
			if (!frame.SavePNG(target))
				return { false, nullptr, std::format("could not write '{}'", target.string()) };
			return { true, { { "path", target.string() }, { "width", frame.Width }, { "height", frame.Height } }, {} };
		});
		SS_INFO("Slapshot editor ready");
	}

	void EditorLayer::OnDetach()
	{
		m_Context.Stop();
	}

	void EditorLayer::OnEvent(Event& e)
	{
		(void)e;
	}

	void EditorLayer::SetStatus(const std::string& text, bool error)
	{
		m_Status = text;
		m_StatusIsError = error;
		if (error)
			SS_ERROR("{}", text);
		else
			SS_INFO("{}", text);
	}

	void EditorLayer::OnUpdate(Timestep ts)
	{
		m_Context.Update(ts);
		m_Context.Render();

		Window& window = Application::Get().GetWindow();
		RenderCommand::SetViewport(0, 0, window.GetFramebufferWidth(), window.GetFramebufferHeight());
		RenderCommand::SetClearColor({ 0.08f, 0.08f, 0.09f, 1.0f });
		RenderCommand::Clear();

		m_ImGui.Begin(ts);
		DrawUI();
		m_ImGui.End();
	}

	void EditorLayer::LayoutWindows()
	{
		ImGuiIO& io = ImGui::GetIO();
#ifdef IMGUI_HAS_DOCK
		ImGui::DockSpaceOverViewport(ImGui::GetMainViewport());
		(void)io;
		m_LastDisplaySize = io.DisplaySize;
#else
		// Without the docking branch: a fixed arrangement that follows the window size.
		bool resized = io.DisplaySize.x != m_LastDisplaySize.x || io.DisplaySize.y != m_LastDisplaySize.y;
		m_LastDisplaySize = io.DisplaySize;
		ImGuiCond condition = resized ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
		float top = ImGui::GetFrameHeight();
		float width = io.DisplaySize.x, height = io.DisplaySize.y - top;
		float left = width * 0.18f, right = width * 0.24f, bottom = height * 0.28f;
		auto place = [&](const char* name, float x, float y, float w, float h)
		{
			(void)name;
			ImGui::SetNextWindowPos(ImVec2(x, top + y), condition);
			ImGui::SetNextWindowSize(ImVec2(w, h), condition);
		};
		place("Scene Hierarchy", 0.0f, 0.0f, left, height - bottom);
		m_Hierarchy.OnImGuiRender();
		place("Content Browser", 0.0f, height - bottom, left, bottom);
		m_ContentBrowser.OnImGuiRender();
		place("Viewport", left, 0.0f, width - left - right, height - bottom);
		m_Viewport.OnImGuiRender();
		float middle = width - left - right;
		place("Console", left, height - bottom, middle * 0.6f, bottom);
		m_Console.OnImGuiRender();
		place("Properties", width - right, 0.0f, right, (height - bottom) * 0.6f);
		m_Properties.OnImGuiRender();
		place("Scene", width - right, (height - bottom) * 0.6f, right, (height - bottom) * 0.4f);
		m_SceneSettings.OnImGuiRender();
		place("Mega Drive", width - right, height - bottom, right, bottom);
		m_MegaDrive.OnImGuiRender();
		place("Tilemap", left + middle * 0.6f, height - bottom, middle * 0.4f, bottom);
		m_Tilemap.OnImGuiRender();
#endif
	}

	void EditorLayer::DrawUI()
	{
		DrawMenuBar();
		HandleShortcuts();
		LayoutWindows();
#ifdef IMGUI_HAS_DOCK
		m_Hierarchy.OnImGuiRender();
		m_ContentBrowser.OnImGuiRender();
		m_Viewport.OnImGuiRender();
		m_Console.OnImGuiRender();
		m_Properties.OnImGuiRender();
		m_SceneSettings.OnImGuiRender();
		m_MegaDrive.OnImGuiRender();
		m_Tilemap.OnImGuiRender();
#endif
		DrawDialogs();
	}

	void EditorLayer::DrawMenuBar()
	{
		if (!ImGui::BeginMainMenuBar())
			return;

		if (ImGui::BeginMenu("File"))
		{
			if (ImGui::MenuItem("New Project..."))
				m_Dialog = Dialog::NewProject;
			if (ImGui::MenuItem("Open Project..."))
				m_Dialog = Dialog::OpenProject;
			if (ImGui::MenuItem("Save Project", nullptr, false, m_Context.HasProject()))
			{
				std::string error;
				if (m_Context.SaveProject(error))
					SetStatus("Project saved");
				else
					SetStatus(error, true);
			}
			ImGui::Separator();
			if (ImGui::MenuItem("New Scene", "Ctrl+N"))
				m_Context.NewScene();
			if (ImGui::MenuItem("Open Scene...", "Ctrl+O"))
				m_Dialog = Dialog::OpenScene;
			if (ImGui::MenuItem("Save Scene", "Ctrl+S"))
			{
				std::string error;
				if (m_Context.GetScenePath().empty())
					m_Dialog = Dialog::SaveSceneAs;
				else if (m_Context.SaveScene("", error))
					SetStatus("Scene saved");
				else
					SetStatus(error, true);
			}
			if (ImGui::MenuItem("Save Scene As..."))
				m_Dialog = Dialog::SaveSceneAs;
			ImGui::Separator();
			if (ImGui::MenuItem("Export Application...", nullptr, false, m_Context.HasProject()))
				m_Dialog = Dialog::Export;
			ImGui::Separator();
			if (ImGui::MenuItem("Exit"))
				Application::Get().Close();
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Scene"))
		{
			if (ImGui::MenuItem("Play", nullptr, false, m_Context.GetSceneState() == SceneState::Edit))
				m_Context.Play();
			if (ImGui::MenuItem("Simulate Physics", nullptr, false, m_Context.GetSceneState() == SceneState::Edit))
				m_Context.Simulate();
			if (ImGui::MenuItem("Stop", nullptr, false, m_Context.GetSceneState() != SceneState::Edit))
				m_Context.Stop();
			ImGui::EndMenu();
		}

		if (!m_Status.empty())
		{
			ImGui::SameLine(ImGui::GetWindowWidth() * 0.5f);
			ImGui::TextColored(m_StatusIsError ? ImVec4(1.0f, 0.4f, 0.4f, 1.0f) : ImVec4(0.6f, 0.9f, 0.6f, 1.0f), "%s", m_Status.c_str());
		}
		ImGui::EndMainMenuBar();
	}

	void EditorLayer::HandleShortcuts()
	{
		ImGuiIO& io = ImGui::GetIO();
		if (io.WantTextInput)
			return;
		bool command = io.KeyCtrl || io.KeySuper;
		if (command && ImGui::IsKeyPressed(ImGuiKey_S))
		{
			std::string error;
			if (m_Context.GetScenePath().empty())
				m_Dialog = Dialog::SaveSceneAs;
			else if (m_Context.SaveScene("", error))
				SetStatus("Scene saved");
			else
				SetStatus(error, true);
		}
		if (command && ImGui::IsKeyPressed(ImGuiKey_N))
			m_Context.NewScene();
		if (command && ImGui::IsKeyPressed(ImGuiKey_O))
			m_Dialog = Dialog::OpenScene;
		if (command && ImGui::IsKeyPressed(ImGuiKey_D))
		{
			if (Entity selected = m_Context.GetSelectedEntity())
				m_Context.SetSelectedEntity(m_Context.GetActiveScene()->DuplicateEntity(selected));
		}
		if (ImGui::IsKeyPressed(ImGuiKey_Delete) && m_Viewport.IsHovered())
		{
			if (Entity selected = m_Context.GetSelectedEntity())
			{
				m_Context.SetSelectedEntity({});
				m_Context.GetActiveScene()->DestroyEntity(selected);
			}
		}
	}

	void EditorLayer::DrawDialogs()
	{
		static const char* titles[] = { "", "New Project", "Open Project", "Open Scene", "Save Scene As", "Export Application" };
		if (m_Dialog == Dialog::None)
			return;

		const char* title = titles[static_cast<int>(m_Dialog)];
		if (!ImGui::IsPopupOpen(title))
			ImGui::OpenPopup(title);

		bool open = true;
		if (ImGui::BeginPopupModal(title, &open, ImGuiWindowFlags_AlwaysAutoResize))
		{
			bool confirm = false;
			switch (m_Dialog)
			{
				case Dialog::NewProject:
					ImGui::InputText("Folder", &m_DialogPath);
					ImGui::InputText("Name", &m_DialogName);
					break;
				case Dialog::OpenProject:
					ImGui::InputText("Project file (.ssproj)", &m_DialogPath);
					break;
				case Dialog::OpenScene:
				case Dialog::SaveSceneAs:
					ImGui::InputText("Asset path (.sscene)", &m_DialogPath);
					break;
				case Dialog::Export:
					ImGui::InputText("Output folder", &m_DialogPath);
					break;
				case Dialog::None:
					break;
			}

			confirm = ImGui::Button("OK");
			ImGui::SameLine();
			if (ImGui::Button("Cancel"))
				open = false;

			if (confirm)
			{
				std::string error;
				bool ok = true;
				switch (m_Dialog)
				{
					case Dialog::NewProject:  ok = m_Context.NewProject(m_DialogPath, m_DialogName, error); break;
					case Dialog::OpenProject: ok = m_Context.OpenProject(m_DialogPath, error); break;
					case Dialog::OpenScene:   ok = m_Context.OpenScene(m_DialogPath, error); break;
					case Dialog::SaveSceneAs: ok = m_Context.SaveScene(m_DialogPath, error); break;
					case Dialog::Export:
					{
						ExportOptions options;
						options.OutputDirectory = m_DialogPath;
						ExportResult result = Exporter::ExportApp(options);
						ok = result.Success;
						error = result.Error;
						if (ok)
							SetStatus(std::format("Exported {}", result.AppPath.string()));
						break;
					}
					case Dialog::None:
						break;
				}
				if (ok)
					open = false;
				else
					SetStatus(error, true);
			}

			if (!open)
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
		if (!open)
			m_Dialog = Dialog::None;
	}

}
