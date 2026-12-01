#include "EditorContext.h"

#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/Project/AssetManager.h"
#include "Slapshot/Project/Project.h"
#include "Slapshot/Renderer/RenderCommand.h"
#include "Slapshot/Renderer/Renderer2D.h"
#include "Slapshot/Scene/SceneSerializer.h"

#include <glm/gtc/matrix_transform.hpp>

#include <charconv>

namespace Slapshot {

	EditorContext::EditorContext()
		: m_EditorCamera(1280.0f, 720.0f)
	{
		FramebufferSpecification specification;
		specification.Width = m_ViewportWidth;
		specification.Height = m_ViewportHeight;
		m_Framebuffer = Framebuffer::Create(specification);
		NewScene();
	}

	bool EditorContext::HasProject() const
	{
		return Project::GetActive() != nullptr;
	}

	bool EditorContext::NewProject(const std::filesystem::path& directory, const std::string& name, std::string& error)
	{
		if (name.empty() || name.find_first_of("/\\:") != std::string::npos)
		{
			error = "a project name must be non-empty and contain no path separators";
			return false;
		}
		if (!FileSystem::CreateDirectories(directory / "Assets" / "Scenes"))
		{
			error = std::format("could not create '{}'", directory.string());
			return false;
		}

		Stop();
		Project::New(directory, name);
		Project::GetActive()->GetConfig().StartScene = "Scenes/Main.sscene";
		NewScene("Main");
		if (!SaveScene("Scenes/Main.sscene", error))
			return false;
		return SaveProject(error);
	}

	bool EditorContext::OpenProject(const std::filesystem::path& projectFile, std::string& error)
	{
		Stop();
		Ref<Project> project = Project::Load(projectFile);
		if (!project)
		{
			error = std::format("could not open the project '{}'", projectFile.string());
			return false;
		}

		const auto& startScene = project->GetConfig().StartScene;
		if (!startScene.empty() && FileSystem::Exists(Project::GetAssetFileSystemPath(startScene)))
			return OpenScene(startScene.generic_string(), error);
		NewScene();
		return true;
	}

	bool EditorContext::SaveProject(std::string& error)
	{
		Ref<Project> project = Project::GetActive();
		if (!project)
		{
			error = "no project is open";
			return false;
		}
		if (!Project::SaveActive(project->GetFilePath()))
		{
			error = std::format("could not write '{}'", project->GetFilePath().string());
			return false;
		}
		return true;
	}

	void EditorContext::NewScene(const std::string& name)
	{
		Stop();
		m_EditorScene = CreateRef<Scene>();
		m_EditorScene->SetName(name);
		m_EditorScene->OnViewportResize(m_ViewportWidth, m_ViewportHeight);
		m_ScenePath.clear();
		SetActiveScene(m_EditorScene);
	}

	bool EditorContext::OpenScene(const std::string& path, std::string& error)
	{
		auto resolved = AssetManager::ResolvePath(path);
		if (!resolved)
		{
			error = std::format("'{}' is outside the asset directory", path);
			return false;
		}

		Ref<Scene> scene = CreateRef<Scene>();
		SceneSerializer serializer(scene);
		if (!serializer.Deserialize(*resolved))
		{
			error = serializer.GetError();
			return false;
		}

		Stop();
		m_EditorScene = scene;
		m_EditorScene->OnViewportResize(m_ViewportWidth, m_ViewportHeight);
		m_ScenePath = path;
		SetActiveScene(m_EditorScene);
		return true;
	}

	bool EditorContext::SaveScene(const std::string& path, std::string& error)
	{
		std::string target = path.empty() ? m_ScenePath : path;
		if (target.empty())
		{
			error = "the scene has no file yet: give a path";
			return false;
		}
		auto resolved = AssetManager::ResolvePath(target);
		if (!resolved)
		{
			error = std::format("'{}' is outside the asset directory", target);
			return false;
		}

		if (!SceneSerializer(m_EditorScene).Serialize(*resolved))
		{
			error = std::format("could not write '{}'", resolved->string());
			return false;
		}
		m_ScenePath = target;
		return true;
	}

	void EditorContext::SetActiveScene(const Ref<Scene>& scene)
	{
		m_ActiveScene = scene;
		m_ActiveScene->OnViewportResize(m_ViewportWidth, m_ViewportHeight);
	}

	void EditorContext::Play()
	{
		if (m_State != SceneState::Edit)
			Stop();
		m_State = SceneState::Play;
		SetActiveScene(Scene::Copy(m_EditorScene));
		m_ActiveScene->OnRuntimeStart();
	}

	void EditorContext::Simulate()
	{
		if (m_State != SceneState::Edit)
			Stop();
		m_State = SceneState::Simulate;
		SetActiveScene(Scene::Copy(m_EditorScene));
		m_ActiveScene->OnSimulationStart();
	}

	void EditorContext::Stop()
	{
		if (m_State == SceneState::Play)
			m_ActiveScene->OnRuntimeStop();
		else if (m_State == SceneState::Simulate)
			m_ActiveScene->OnSimulationStop();
		m_State = SceneState::Edit;
		if (m_EditorScene)
			SetActiveScene(m_EditorScene);
	}

	void EditorContext::SetPaused(bool paused)
	{
		m_ActiveScene->SetPaused(paused);
	}

	bool EditorContext::IsPaused() const
	{
		return m_ActiveScene->IsPaused();
	}

	void EditorContext::Step(uint32_t frames, float timestep)
	{
		for (uint32_t i = 0; i < frames; i++)
		{
			if (m_ActiveScene->IsPaused())
				m_ActiveScene->Step(1);
			Update(timestep);
		}
		Render();
	}

	Entity EditorContext::GetSelectedEntity()
	{
		return m_SelectedID == 0 ? Entity{} : m_ActiveScene->GetEntityByUUID(m_SelectedID);
	}

	void EditorContext::SetSelectedEntity(Entity entity)
	{
		m_SelectedID = entity ? entity.GetUUID() : UUID(0);
	}

	Entity EditorContext::FindEntity(const std::string& idOrName)
	{
		uint64_t id = 0;
		auto [end, error] = std::from_chars(idOrName.data(), idOrName.data() + idOrName.size(), id);
		if (error == std::errc() && end == idOrName.data() + idOrName.size())
		{
			if (Entity entity = m_ActiveScene->GetEntityByUUID(id))
				return entity;
		}
		return m_ActiveScene->FindEntityByName(idOrName);
	}

	void EditorContext::ResizeViewport(uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0 || width > Framebuffer::MaxSize || height > Framebuffer::MaxSize)
			return;
		m_ViewportWidth = width;
		m_ViewportHeight = height;
		m_Framebuffer->Resize(width, height);
		m_EditorCamera.SetViewportSize(static_cast<float>(width), static_cast<float>(height));
		m_EditorScene->OnViewportResize(width, height);
		m_ActiveScene->OnViewportResize(width, height);
	}

	void EditorContext::Update(float timestep)
	{
		switch (m_State)
		{
			case SceneState::Edit:     break;
			case SceneState::Play:     m_ActiveScene->UpdateRuntime(timestep); break;
			case SceneState::Simulate: m_ActiveScene->UpdateSimulation(timestep); break;
		}
	}

	void EditorContext::Render()
	{
		const SceneSettings& settings = m_ActiveScene->GetSettings();
		Renderer2D::ResetStats();

		if (m_State == SceneState::Play)
		{
			m_Framebuffer->Bind();
			m_Framebuffer->ClearEntityIDs(-1);
			m_Presenter.Present(*m_ActiveScene, m_ViewportWidth, m_ViewportHeight);
			// The presenter may have drawn through its own framebuffer; draw targets are restored.
			m_Framebuffer->Unbind();
			return;
		}

		m_ActiveScene->OnViewportResize(m_ViewportWidth, m_ViewportHeight);
		m_Framebuffer->Bind();
		RenderCommand::SetClearColor(settings.ClearColor);
		RenderCommand::Clear();
		m_Framebuffer->ClearEntityIDs(-1);
		m_ActiveScene->RenderEditor(m_EditorCamera);
		RenderOverlay();
		m_Framebuffer->Unbind();
	}

	void EditorContext::RenderOverlay()
	{
		Renderer2D::BeginScene(m_EditorCamera);

		if (ShowColliders)
		{
			for (EntityHandle handle : m_ActiveScene->GetAllEntitiesWith<BoxCollider2DComponent>())
			{
				Entity entity{ handle, m_ActiveScene.get() };
				const auto& transform = entity.GetComponent<TransformComponent>();
				const auto& box = entity.GetComponent<BoxCollider2DComponent>();
				glm::mat4 matrix = glm::translate(glm::mat4(1.0f), transform.Translation)
					* glm::rotate(glm::mat4(1.0f), transform.Rotation.z, glm::vec3(0.0f, 0.0f, 1.0f))
					* glm::translate(glm::mat4(1.0f), glm::vec3(box.Offset, 0.001f))
					* glm::scale(glm::mat4(1.0f), glm::vec3(box.Size * 2.0f * glm::vec2(transform.Scale), 1.0f));
				Renderer2D::DrawRect(matrix, { 0.0f, 1.0f, 0.0f, 1.0f });
			}
			for (EntityHandle handle : m_ActiveScene->GetAllEntitiesWith<CircleCollider2DComponent>())
			{
				Entity entity{ handle, m_ActiveScene.get() };
				const auto& transform = entity.GetComponent<TransformComponent>();
				const auto& circle = entity.GetComponent<CircleCollider2DComponent>();
				glm::vec3 translation = transform.Translation + glm::vec3(circle.Offset, 0.001f);
				glm::vec3 scale = glm::vec3(transform.Scale.x * circle.Radius * 2.0f);
				Renderer2D::DrawCircle(glm::translate(glm::mat4(1.0f), translation) * glm::scale(glm::mat4(1.0f), scale), { 0.0f, 1.0f, 0.0f, 1.0f }, 0.05f);
			}
		}

		// The selection outline.
		if (Entity selected = GetSelectedEntity())
			Renderer2D::DrawRect(selected.GetComponent<TransformComponent>().GetTransform(), { 1.0f, 0.5f, 0.0f, 1.0f });

		Renderer2D::EndScene();
	}

	Image EditorContext::ReadViewport()
	{
		return m_Framebuffer->ReadColor();
	}

	Entity EditorContext::PickEntity(int x, int y)
	{
		int id = m_Framebuffer->ReadEntityID(x, y);
		if (id < 0)
			return {};
		Entity entity{ static_cast<EntityHandle>(id), m_ActiveScene.get() };
		return entity ? entity : Entity{};
	}

}
