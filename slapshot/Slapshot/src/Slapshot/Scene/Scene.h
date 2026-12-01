#pragma once

#include "Slapshot/Core/Timestep.h"
#include "Slapshot/Core/UUID.h"
#include "Slapshot/Renderer/EditorCamera.h"
#include "Slapshot/Renderer/PostProcess.h"
#include "Slapshot/Renderer/ViewportScaler.h"
#include "Slapshot/Scene/Components.h"
#include "Slapshot/Scene/Registry.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Slapshot {

	class Entity;
	class PhysicsWorld2D;
	class ScriptEngine;

	struct SceneSettings
	{
		glm::vec4 ClearColor{ 0.1f, 0.1f, 0.1f, 1.0f };
		glm::vec2 Gravity{ 0.0f, -9.8f };

		// Pixel-perfect presentation: the scene is rendered at exactly ReferenceWidth x
		// ReferenceHeight pixels and scaled to the window with `Scale`.
		bool PixelPerfect = false;
		uint32_t ReferenceWidth = 320;
		uint32_t ReferenceHeight = 224;
		ScaleMode Scale = ScaleMode::IntegerScale;
		float PixelAspectRatio = 1.0f;

		PostProcessSettings PostProcess;
	};

	class Scene
	{
	public:
		Scene();
		~Scene();

		Scene(const Scene&) = delete;
		Scene& operator=(const Scene&) = delete;

		// A deep copy with the same entity UUIDs; runtime state (physics, scripts, audio) is not copied.
		static Ref<Scene> Copy(const Ref<Scene>& other);

		Entity CreateEntity(const std::string& name = std::string());
		Entity CreateEntityWithUUID(UUID uuid, const std::string& name = std::string());
		// While the scene is updating, destruction is deferred to the end of the current phase so
		// scripts can destroy entities (including themselves) safely.
		void DestroyEntity(Entity entity);
		Entity DuplicateEntity(Entity entity);

		void OnRuntimeStart();
		void OnRuntimeStop();

		// Physics only, for previewing a simulation in the editor without running scripts.
		void OnSimulationStart();
		void OnSimulationStop();

		// Advance and draw. These are UpdateX followed by RenderX.
		void OnUpdateRuntime(Timestep ts);
		void OnUpdateSimulation(Timestep ts, const EditorCamera& camera);
		void OnUpdateEditor(Timestep ts, const EditorCamera& camera);

		// Advance without drawing.
		void UpdateRuntime(Timestep ts);
		void UpdateSimulation(Timestep ts);

		// Draw into the current render target. RenderRuntime uses the primary camera entity and
		// draws nothing but the clear colour when there is none.
		void RenderRuntime();
		void RenderEditor(const EditorCamera& camera);
		void RenderScene(const glm::mat4& viewProjection);

		void OnViewportResize(uint32_t width, uint32_t height);

		Entity FindEntityByName(std::string_view name);
		Entity GetEntityByUUID(UUID uuid);
		Entity GetPrimaryCameraEntity();
		std::vector<Entity> GetAllEntities();

		bool IsRunning() const { return m_IsRunning; }
		bool IsPaused() const { return m_IsPaused; }
		void SetPaused(bool paused) { m_IsPaused = paused; }
		// While paused, lets the next `frames` updates run.
		void Step(int frames = 1);

		// Creates an entity from a prefab file (a serialized entity) at `translation`, with a new
		// UUID. Returns an invalid entity when the prefab cannot be loaded.
		Entity InstantiatePrefab(const std::string& assetPath, const glm::vec3& translation);

		template<typename... Components>
		std::vector<EntityHandle> GetAllEntitiesWith() const
		{
			return m_Registry.View<Components...>();
		}

		SceneSettings& GetSettings() { return m_Settings; }
		const SceneSettings& GetSettings() const { return m_Settings; }

		const std::string& GetName() const { return m_Name; }
		void SetName(const std::string& name) { m_Name = name; }

		uint32_t GetViewportWidth() const { return m_ViewportWidth; }
		uint32_t GetViewportHeight() const { return m_ViewportHeight; }

		// Seconds of game time simulated since OnRuntimeStart.
		float GetTime() const { return m_Time; }
		uint64_t GetFrameCount() const { return m_FrameCount; }

		// Null unless the runtime (or, for physics, the simulation) is running.
		PhysicsWorld2D* GetPhysicsWorld() { return m_PhysicsWorld.get(); }
		ScriptEngine* GetScriptEngine() { return m_ScriptEngine.get(); }

		// Tells the scene a physics component of this entity changed so its body is rebuilt.
		void MarkPhysicsDirty(EntityHandle entity);
		// Starts the entity's Mega Drive module now instead of at its first update. Returns false
		// (with the reason in the component's Error) when it cannot start.
		bool StartMegaDrive(Entity entity);
		// Loads the cached asset references of an entity's components now (they are otherwise
		// loaded on first use). Returns false when any referenced asset failed to load.
		bool ResolveAssets(Entity entity);
	private:
		// Called by Entity when components come and go (defined in Entity.h).
		template<typename T>
		void OnComponentAdded(EntityHandle entity, T& component);
		template<typename T>
		void OnComponentRemoved(EntityHandle entity);

		void OnCameraAdded(CameraComponent& component);
		void OnRigidbodyRemoved(EntityHandle entity);
		void OnScriptRemoved(EntityHandle entity);
		void OnAudioSourceRemoved(EntityHandle entity);
		void OnMegaDriveRemoved(EntityHandle entity);

		void OnPhysics2DStart();
		void OnPhysics2DStop();
		void StepPhysics(Timestep ts);
		void SyncPhysicsBodies();

		void UpdateAnimators(Timestep ts);
		void UpdateScripts(Timestep ts);
		void UpdateMegaDrives(Timestep ts);
		void StartAudio();
		void StopAudio();
		void StopMegaDrives();
		void FlushDestroyQueue();
		void DestroyEntityNow(Entity entity);
		bool ShouldUpdate();

		void ResolveSprite(SpriteRendererComponent& sprite);
		void ResolveTilemap(TilemapComponent& tilemap);
		void DrawTilemapLayer(const glm::mat4& viewProjection, EntityHandle entity, const TransformComponent& transform, TilemapComponent& tilemap, size_t layerIndex, bool highPriority);
	private:
		Registry m_Registry;
		std::string m_Name = "Untitled";
		SceneSettings m_Settings;
		uint32_t m_ViewportWidth = 0, m_ViewportHeight = 0;
		bool m_IsRunning = false;
		bool m_IsPaused = false;
		int m_StepFrames = 0;
		bool m_IsUpdating = false;
		float m_Time = 0.0f;
		uint64_t m_FrameCount = 0;

		Scope<PhysicsWorld2D> m_PhysicsWorld;
		Scope<ScriptEngine> m_ScriptEngine;

		std::unordered_map<UUID, EntityHandle> m_EntityMap;
		std::vector<EntityHandle> m_DestroyQueue;
		std::unordered_set<EntityHandle> m_PhysicsDirty;

		friend class Entity;
		friend class SceneSerializer;
	};

}
