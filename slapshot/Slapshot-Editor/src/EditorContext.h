#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Renderer/EditorCamera.h"
#include "Slapshot/Renderer/Framebuffer.h"
#include "Slapshot/Scene/Entity.h"
#include "Slapshot/Scene/Scene.h"
#include "Slapshot/Scene/ScenePresenter.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Slapshot {

	enum class SceneState : uint8_t
	{
		Edit = 0, Play, Simulate
	};

	// Everything the editor works on, independent of any user interface: the open project and
	// scene, play mode, the selection, the viewport. The ImGui panels and the agent protocol are
	// both thin layers over this class, so a person and an AI agent always do the same thing
	// when they do the same operation.
	class EditorContext
	{
	public:
		EditorContext();

		// --- Projects and scenes -----------------------------------------------------------

		bool NewProject(const std::filesystem::path& directory, const std::string& name, std::string& error);
		bool OpenProject(const std::filesystem::path& projectFile, std::string& error);
		bool SaveProject(std::string& error);
		bool HasProject() const;

		void NewScene(const std::string& name = "Untitled");
		// Paths are relative to the project's asset directory (or absolute).
		bool OpenScene(const std::string& path, std::string& error);
		// Saves to `path`, or to the scene's current file when `path` is empty.
		bool SaveScene(const std::string& path, std::string& error);
		const std::string& GetScenePath() const { return m_ScenePath; }

		// The scene being edited, and the one being shown (the play copy while playing).
		const Ref<Scene>& GetEditorScene() const { return m_EditorScene; }
		const Ref<Scene>& GetActiveScene() const { return m_ActiveScene; }

		// --- Play mode ---------------------------------------------------------------------

		// Play runs a copy of the scene; Stop throws the copy away and returns to the edited scene.
		void Play();
		void Simulate();
		void Stop();
		SceneState GetSceneState() const { return m_State; }
		void SetPaused(bool paused);
		bool IsPaused() const;
		// Advances the active scene by `frames` updates of `timestep` (rendering the last one).
		void Step(uint32_t frames, float timestep);

		// --- Selection and editing ---------------------------------------------------------

		Entity GetSelectedEntity();
		void SetSelectedEntity(Entity entity);
		Entity FindEntity(const std::string& idOrName);

		// --- Viewport ----------------------------------------------------------------------

		void ResizeViewport(uint32_t width, uint32_t height);
		uint32_t GetViewportWidth() const { return m_ViewportWidth; }
		uint32_t GetViewportHeight() const { return m_ViewportHeight; }
		EditorCamera& GetEditorCamera() { return m_EditorCamera; }
		const Ref<Framebuffer>& GetFramebuffer() const { return m_Framebuffer; }

		// Advances the active scene by `timestep` (unless editing) and draws it into the viewport
		// framebuffer: through the editor camera while editing or simulating, through the scene's
		// primary camera while playing. With PixelPerfect scenes the play view is drawn at the
		// reference resolution and scaled.
		void Update(float timestep);
		void Render();
		// The last rendered viewport image.
		Image ReadViewport();

		// The entity under a viewport pixel (origin top-left), or an invalid entity.
		Entity PickEntity(int x, int y);

		// Show physics colliders and camera bounds in the viewport.
		bool ShowColliders = false;
	private:
		void SetActiveScene(const Ref<Scene>& scene);
		void RenderOverlay();
	private:
		Ref<Scene> m_EditorScene;
		Ref<Scene> m_ActiveScene;
		std::string m_ScenePath;
		SceneState m_State = SceneState::Edit;
		// By UUID, so the selection survives entering and leaving play mode.
		UUID m_SelectedID = 0;

		EditorCamera m_EditorCamera;
		Ref<Framebuffer> m_Framebuffer;
		ScenePresenter m_Presenter;
		uint32_t m_ViewportWidth = 1280, m_ViewportHeight = 720;
	};

}
