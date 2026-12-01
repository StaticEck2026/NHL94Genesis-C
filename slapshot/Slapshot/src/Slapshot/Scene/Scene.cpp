#include "Slapshot/Scene/Scene.h"

#include "Slapshot/Audio/AudioEngine.h"
#include "Slapshot/Physics/PhysicsWorld2D.h"
#include "Slapshot/Project/AssetManager.h"
#include "Slapshot/Renderer/Renderer2D.h"
#include "Slapshot/Scene/ComponentRegistry.h"
#include "Slapshot/Scene/Entity.h"
#include "Slapshot/Scene/SceneSerializer.h"
#include "Slapshot/Scripting/ScriptEngine.h"

#include <algorithm>
#include <cmath>

namespace Slapshot {

	namespace {

		// Upper bound on tiles drawn per tilemap layer pass, as a guard against degenerate cameras.
		constexpr int64_t c_MaxVisibleTilesPerAxis = 1024;

		enum class DrawKind : uint8_t
		{
			Sprite, Circle, Text, TilemapLow, TilemapHigh, MegaDrive
		};

		struct DrawItem
		{
			int32_t Layer;
			float Z;
			DrawKind Kind;
			EntityHandle Entity;
			uint32_t Index;
		};

		void SetSourceRectTexCoords(SpriteDrawParams& params, const glm::vec4& rect, const Ref<Texture2D>& texture)
		{
			glm::vec2 size(static_cast<float>(texture->GetWidth()), static_cast<float>(texture->GetHeight()));
			glm::vec2 min(rect.x / size.x, rect.y / size.y);
			glm::vec2 max((rect.x + rect.z) / size.x, (rect.y + rect.w) / size.y);
			params.TexCoords[0] = { min.x, min.y };
			params.TexCoords[1] = { max.x, min.y };
			params.TexCoords[2] = { max.x, max.y };
			params.TexCoords[3] = { min.x, max.y };
		}

	}

	Scene::Scene() = default;

	Scene::~Scene()
	{
		if (m_IsRunning)
			OnRuntimeStop();
		else if (m_PhysicsWorld)
			OnSimulationStop();
	}

	Ref<Scene> Scene::Copy(const Ref<Scene>& other)
	{
		Ref<Scene> newScene = CreateRef<Scene>();

		newScene->m_Name = other->m_Name;
		newScene->m_Settings = other->m_Settings;
		newScene->m_ViewportWidth = other->m_ViewportWidth;
		newScene->m_ViewportHeight = other->m_ViewportHeight;

		for (EntityHandle handle : other->m_Registry.GetAllEntities())
		{
			Entity source{ handle, other.get() };
			Entity destination = newScene->CreateEntityWithUUID(source.GetUUID(), source.GetName());
			for (const ComponentInfo& info : ComponentRegistry::GetAll())
				info.Copy(source, destination);

			// Runtime state belongs to the scene it was created in.
			if (auto* megaDrive = destination.TryGetComponent<MegaDriveComponent>())
			{
				megaDrive->Runtime.reset();
				megaDrive->Display.reset();
				megaDrive->MirrorPalette.reset();
				megaDrive->Error.clear();
			}
			if (auto* audio = destination.TryGetComponent<AudioSourceComponent>())
				audio->Voice = 0;
		}

		return newScene;
	}

	Entity Scene::CreateEntity(const std::string& name)
	{
		return CreateEntityWithUUID(UUID(), name);
	}

	Entity Scene::CreateEntityWithUUID(UUID uuid, const std::string& name)
	{
		EntityHandle handle = m_Registry.Create();
		if (handle == NullEntity)
		{
			SS_CORE_ERROR("Scene '{}' is full: cannot create more than {} entities", m_Name, Registry::MaxEntities);
			return {};
		}

		// Two entities can never share a UUID; a duplicate (a hand-edited scene file) gets a new one.
		if (uuid == 0 || m_EntityMap.contains(uuid))
			uuid = UUID();

		Entity entity = { handle, this };
		entity.AddComponent<IDComponent>(uuid);
		entity.AddComponent<TransformComponent>();
		auto& tag = entity.AddComponent<TagComponent>();
		tag.Tag = name.empty() ? "Entity" : name;

		m_EntityMap[uuid] = handle;

		return entity;
	}

	void Scene::DestroyEntity(Entity entity)
	{
		if (!entity || entity.GetScene() != this)
			return;

		if (m_IsUpdating)
		{
			if (std::find(m_DestroyQueue.begin(), m_DestroyQueue.end(), entity.GetHandle()) == m_DestroyQueue.end())
				m_DestroyQueue.push_back(entity.GetHandle());
			return;
		}

		DestroyEntityNow(entity);
	}

	void Scene::DestroyEntityNow(Entity entity)
	{
		if (!entity)
			return;

		if (m_ScriptEngine)
			m_ScriptEngine->DestroyEntity(entity);
		if (m_PhysicsWorld)
			m_PhysicsWorld->DestroyBody(entity);
		if (entity.HasComponent<AudioSourceComponent>())
			OnAudioSourceRemoved(entity);
		if (entity.HasComponent<MegaDriveComponent>())
			OnMegaDriveRemoved(entity);

		m_PhysicsDirty.erase(entity.GetHandle());
		m_EntityMap.erase(entity.GetUUID());
		m_Registry.Destroy(entity);
	}

	void Scene::FlushDestroyQueue()
	{
		// Destroying an entity can run OnDestroy scripts that queue more destructions.
		bool wasUpdating = m_IsUpdating;
		while (!m_DestroyQueue.empty())
		{
			std::vector<EntityHandle> queue;
			queue.swap(m_DestroyQueue);
			m_IsUpdating = true;
			for (EntityHandle handle : queue)
			{
				m_IsUpdating = false;
				DestroyEntityNow({ handle, this });
				m_IsUpdating = true;
			}
		}
		m_IsUpdating = wasUpdating;
	}

	Entity Scene::DuplicateEntity(Entity entity)
	{
		if (!entity)
			return {};

		// Copy name because we're going to modify component data structure
		std::string name = entity.GetName();
		Entity newEntity = CreateEntity(name);
		if (!newEntity)
			return {};

		for (const ComponentInfo& info : ComponentRegistry::GetAll())
			info.Copy(entity, newEntity);

		if (auto* megaDrive = newEntity.TryGetComponent<MegaDriveComponent>())
		{
			megaDrive->Runtime.reset();
			megaDrive->Display.reset();
			megaDrive->MirrorPalette.reset();
			megaDrive->Error.clear();
		}
		if (auto* audio = newEntity.TryGetComponent<AudioSourceComponent>())
			audio->Voice = 0;
		MarkPhysicsDirty(newEntity);
		return newEntity;
	}

	Entity Scene::InstantiatePrefab(const std::string& assetPath, const glm::vec3& translation)
	{
		Entity entity = SceneSerializer::InstantiatePrefab(*this, assetPath);
		if (!entity)
			return {};

		entity.GetComponent<TransformComponent>().Translation = translation;
		MarkPhysicsDirty(entity);
		return entity;
	}

	void Scene::OnRuntimeStart()
	{
		if (m_IsRunning)
			return;

		m_IsRunning = true;
		m_Time = 0.0f;
		m_FrameCount = 0;

		OnPhysics2DStart();

		// Scripting
		m_ScriptEngine = CreateScope<ScriptEngine>(this);
		m_IsUpdating = true;
		for (EntityHandle handle : m_Registry.View<ScriptComponent>())
		{
			Entity entity = { handle, this };
			if (entity)
				m_ScriptEngine->InstantiateEntity(entity);
		}
		m_IsUpdating = false;
		FlushDestroyQueue();

		StartAudio();
	}

	void Scene::OnRuntimeStop()
	{
		if (!m_IsRunning)
			return;

		// Let scripts say goodbye while the world still exists.
		if (m_ScriptEngine)
		{
			m_IsUpdating = true;
			for (EntityHandle handle : m_Registry.View<ScriptComponent>())
				m_ScriptEngine->DestroyEntity({ handle, this });
			m_IsUpdating = false;
			FlushDestroyQueue();
		}

		StopAudio();
		StopMegaDrives();
		OnPhysics2DStop();
		m_ScriptEngine.reset();

		m_IsRunning = false;
	}

	void Scene::OnSimulationStart()
	{
		OnPhysics2DStart();
	}

	void Scene::OnSimulationStop()
	{
		OnPhysics2DStop();
	}

	bool Scene::ShouldUpdate()
	{
		if (!m_IsPaused)
			return true;
		if (m_StepFrames > 0)
		{
			m_StepFrames--;
			return true;
		}
		return false;
	}

	void Scene::Step(int frames)
	{
		m_StepFrames = std::max(frames, 0);
	}

	void Scene::OnUpdateRuntime(Timestep ts)
	{
		UpdateRuntime(ts);
		RenderRuntime();
	}

	void Scene::OnUpdateSimulation(Timestep ts, const EditorCamera& camera)
	{
		UpdateSimulation(ts);
		RenderEditor(camera);
	}

	void Scene::OnUpdateEditor(Timestep ts, const EditorCamera& camera)
	{
		(void)ts;
		RenderEditor(camera);
	}

	void Scene::UpdateRuntime(Timestep ts)
	{
		if (!m_IsRunning || !ShouldUpdate())
			return;

		m_IsUpdating = true;
		UpdateScripts(ts);
		FlushDestroyQueue();

		StepPhysics(ts);
		FlushDestroyQueue();

		UpdateAnimators(ts);
		UpdateMegaDrives(ts);
		m_IsUpdating = false;
		FlushDestroyQueue();

		m_Time += ts.GetSeconds();
		m_FrameCount++;
	}

	void Scene::UpdateSimulation(Timestep ts)
	{
		if (!m_PhysicsWorld || !ShouldUpdate())
			return;

		m_IsUpdating = true;
		StepPhysics(ts);
		m_IsUpdating = false;
		FlushDestroyQueue();
	}

	void Scene::UpdateScripts(Timestep ts)
	{
		if (!m_ScriptEngine)
			return;

		for (EntityHandle handle : m_Registry.View<ScriptComponent>())
		{
			Entity entity = { handle, this };
			// An earlier script this frame may have destroyed the entity or removed its script.
			if (!entity || !entity.HasComponent<ScriptComponent>())
				continue;

			// Entities spawned while running get their script on the next update.
			if (!m_ScriptEngine->WasAttempted(handle))
				m_ScriptEngine->InstantiateEntity(entity);
			if (entity && m_ScriptEngine->HasInstance(handle))
				m_ScriptEngine->UpdateEntity(entity, ts.GetSeconds());
		}
	}

	void Scene::UpdateAnimators(Timestep ts)
	{
		for (EntityHandle handle : m_Registry.View<SpriteAnimatorComponent>())
		{
			auto& animator = m_Registry.Get<SpriteAnimatorComponent>(handle);
			if (animator.CurrentAnimation < 0 || static_cast<size_t>(animator.CurrentAnimation) >= animator.Animations.size())
				continue;

			const SpriteAnimation& animation = animator.Animations[static_cast<size_t>(animator.CurrentAnimation)];
			if (animation.Frames.empty())
				continue;
			if (animator.CurrentFrame >= animation.Frames.size())
				animator.CurrentFrame = 0;

			if (animator.Playing && !animator.Finished && animator.Speed > 0.0f)
			{
				animator.FrameTime += ts.GetSeconds() * animator.Speed;
				// A long frame can skip several animation frames; bound the loop for zero durations.
				for (size_t guard = 0; guard <= animation.Frames.size() * 4; guard++)
				{
					float duration = std::max(animation.Frames[animator.CurrentFrame].Duration, 1.0e-4f);
					if (animator.FrameTime < duration)
						break;

					animator.FrameTime -= duration;
					if (animator.CurrentFrame + 1 < animation.Frames.size())
					{
						animator.CurrentFrame++;
					}
					else if (animation.Loop)
					{
						animator.CurrentFrame = 0;
					}
					else
					{
						animator.Finished = true;
						animator.FrameTime = 0.0f;
						break;
					}
				}
			}

			if (auto* sprite = m_Registry.TryGet<SpriteRendererComponent>(handle))
				sprite->SourceRect = animation.Frames[animator.CurrentFrame].SourceRect;
		}
	}

	void Scene::OnPhysics2DStart()
	{
		if (m_PhysicsWorld)
			return;

		m_PhysicsWorld = CreateScope<PhysicsWorld2D>(m_Settings.Gravity);
		m_PhysicsDirty.clear();
		SyncPhysicsBodies();
	}

	void Scene::OnPhysics2DStop()
	{
		m_PhysicsWorld.reset();
		m_PhysicsDirty.clear();
	}

	void Scene::MarkPhysicsDirty(EntityHandle entity)
	{
		if (m_PhysicsWorld)
			m_PhysicsDirty.insert(entity);
	}

	void Scene::SyncPhysicsBodies()
	{
		for (EntityHandle handle : m_Registry.View<Rigidbody2DComponent>())
		{
			bool dirty = m_PhysicsDirty.contains(handle);
			if (m_PhysicsWorld->HasBody(handle) && !dirty)
				continue;

			// A rebuilt body keeps moving the way the old one did.
			glm::vec2 linearVelocity = m_PhysicsWorld->GetLinearVelocity(handle);
			float angularVelocity = m_PhysicsWorld->GetAngularVelocity(handle);
			bool hadBody = m_PhysicsWorld->HasBody(handle);

			m_PhysicsWorld->CreateBody(handle, m_Registry.Get<TransformComponent>(handle), m_Registry.Get<Rigidbody2DComponent>(handle),
				m_Registry.TryGet<BoxCollider2DComponent>(handle), m_Registry.TryGet<CircleCollider2DComponent>(handle));

			if (hadBody)
			{
				m_PhysicsWorld->SetLinearVelocity(handle, linearVelocity);
				m_PhysicsWorld->SetAngularVelocity(handle, angularVelocity);
			}
		}
		m_PhysicsDirty.clear();
	}

	void Scene::StepPhysics(Timestep ts)
	{
		if (!m_PhysicsWorld)
			return;

		SyncPhysicsBodies();
		m_PhysicsWorld->Step(ts.GetSeconds());

		// Retrieve transform from Box2D
		for (EntityHandle handle : m_Registry.View<Rigidbody2DComponent>())
		{
			glm::vec2 position;
			float angle;
			if (!m_PhysicsWorld->GetTransform(handle, position, angle))
				continue;

			auto& transform = m_Registry.Get<TransformComponent>(handle);
			transform.Translation.x = position.x;
			transform.Translation.y = position.y;
			transform.Rotation.z = angle;
		}

		std::vector<Contact2D> contacts = m_PhysicsWorld->ConsumeContacts();
		if (!m_ScriptEngine)
			return;

		for (const Contact2D& contact : contacts)
		{
			Entity a = { contact.EntityA, this };
			Entity b = { contact.EntityB, this };
			if (!a || !b)
				continue;

			if (m_ScriptEngine->HasInstance(a))
				m_ScriptEngine->OnCollision(a, b, contact.Begin);
			if (a && b && m_ScriptEngine->HasInstance(b))
				m_ScriptEngine->OnCollision(b, a, contact.Begin);
		}
	}

	void Scene::StartAudio()
	{
		for (EntityHandle handle : m_Registry.View<AudioSourceComponent>())
		{
			auto& source = m_Registry.Get<AudioSourceComponent>(handle);
			if (!source.PlayOnStart || source.ClipPath.empty())
				continue;

			if (!source.Clip)
				source.Clip = AssetManager::GetAudioClip(source.ClipPath);
			source.Voice = AudioEngine::Play(source.Clip, source.Volume, source.Pan, source.Loop);
		}
	}

	void Scene::StopAudio()
	{
		for (EntityHandle handle : m_Registry.View<AudioSourceComponent>())
		{
			auto& source = m_Registry.Get<AudioSourceComponent>(handle);
			AudioEngine::Stop(source.Voice);
			source.Voice = 0;
		}
	}

	void Scene::OnViewportResize(uint32_t width, uint32_t height)
	{
		if (m_ViewportWidth == width && m_ViewportHeight == height)
			return;

		m_ViewportWidth = width;
		m_ViewportHeight = height;

		// Resize our non-FixedAspectRatio cameras
		for (EntityHandle handle : m_Registry.View<CameraComponent>())
		{
			auto& cameraComponent = m_Registry.Get<CameraComponent>(handle);
			if (!cameraComponent.FixedAspectRatio)
				cameraComponent.Camera.SetViewportSize(width, height);
		}
	}

	Entity Scene::GetPrimaryCameraEntity()
	{
		for (EntityHandle handle : m_Registry.View<CameraComponent>())
		{
			const auto& camera = m_Registry.Get<CameraComponent>(handle);
			if (camera.Primary)
				return Entity{ handle, this };
		}
		return {};
	}

	Entity Scene::FindEntityByName(std::string_view name)
	{
		for (EntityHandle handle : m_Registry.View<TagComponent>())
		{
			const TagComponent& tc = m_Registry.Get<TagComponent>(handle);
			if (tc.Tag == name)
				return Entity{ handle, this };
		}
		return {};
	}

	Entity Scene::GetEntityByUUID(UUID uuid)
	{
		auto it = m_EntityMap.find(uuid);
		if (it != m_EntityMap.end())
			return { it->second, this };

		return {};
	}

	std::vector<Entity> Scene::GetAllEntities()
	{
		std::vector<Entity> entities;
		for (EntityHandle handle : m_Registry.GetAllEntities())
			entities.push_back({ handle, this });
		return entities;
	}

	bool Scene::ResolveAssets(Entity entity)
	{
		if (!entity)
			return false;

		bool ok = true;
		if (auto* sprite = entity.TryGetComponent<SpriteRendererComponent>())
		{
			ResolveSprite(*sprite);
			ok &= sprite->TexturePath.empty() || sprite->Texture != nullptr;
		}
		if (auto* tilemap = entity.TryGetComponent<TilemapComponent>())
		{
			ResolveTilemap(*tilemap);
			ok &= tilemap->TilesetPath.empty() || tilemap->Tileset != nullptr;
		}
		if (auto* audio = entity.TryGetComponent<AudioSourceComponent>())
		{
			if (!audio->Clip && !audio->ClipPath.empty())
				audio->Clip = AssetManager::GetAudioClip(audio->ClipPath);
			ok &= audio->ClipPath.empty() || audio->Clip != nullptr;
		}
		return ok;
	}

	void Scene::ResolveSprite(SpriteRendererComponent& sprite)
	{
		if (sprite.Texture || sprite.TexturePath.empty())
			return;

		if (!sprite.PalettePath.empty())
		{
			sprite.PaletteAsset = AssetManager::GetPalette(sprite.PalettePath);
			sprite.Texture = AssetManager::GetIndexedTexture(sprite.TexturePath, sprite.PaletteAsset, static_cast<uint32_t>(std::max(sprite.PaletteRow, 0)));
		}
		else
		{
			sprite.Texture = AssetManager::GetTexture(sprite.TexturePath, sprite.Filter);
		}
	}

	void Scene::ResolveTilemap(TilemapComponent& tilemap)
	{
		if (tilemap.Tileset || tilemap.TilesetPath.empty())
			return;

		if (!tilemap.PalettePath.empty())
		{
			tilemap.PaletteAsset = AssetManager::GetPalette(tilemap.PalettePath);
			// Tilesets are indexed against row 0; each tile then picks its row when drawn.
			tilemap.Tileset = AssetManager::GetIndexedTexture(tilemap.TilesetPath, tilemap.PaletteAsset, 0);
		}
		else
		{
			tilemap.Tileset = AssetManager::GetTexture(tilemap.TilesetPath);
		}
	}

	void Scene::RenderRuntime()
	{
		Entity cameraEntity = GetPrimaryCameraEntity();
		if (!cameraEntity)
			return;

		const Camera& camera = cameraEntity.GetComponent<CameraComponent>().Camera;
		glm::mat4 cameraTransform = cameraEntity.GetComponent<TransformComponent>().GetTransform();
		RenderScene(camera.GetProjection() * glm::inverse(cameraTransform));
	}

	void Scene::RenderEditor(const EditorCamera& camera)
	{
		RenderScene(camera.GetViewProjection());
	}

	void Scene::RenderScene(const glm::mat4& viewProjection)
	{
		std::vector<DrawItem> items;

		for (EntityHandle handle : m_Registry.View<SpriteRendererComponent>())
		{
			const auto& sprite = m_Registry.Get<SpriteRendererComponent>(handle);
			items.push_back({ sprite.SortingLayer, m_Registry.Get<TransformComponent>(handle).Translation.z, DrawKind::Sprite, handle, 0 });
		}
		for (EntityHandle handle : m_Registry.View<CircleRendererComponent>())
		{
			const auto& circle = m_Registry.Get<CircleRendererComponent>(handle);
			items.push_back({ circle.SortingLayer, m_Registry.Get<TransformComponent>(handle).Translation.z, DrawKind::Circle, handle, 0 });
		}
		for (EntityHandle handle : m_Registry.View<TextComponent>())
		{
			const auto& text = m_Registry.Get<TextComponent>(handle);
			items.push_back({ text.SortingLayer, m_Registry.Get<TransformComponent>(handle).Translation.z, DrawKind::Text, handle, 0 });
		}
		for (EntityHandle handle : m_Registry.View<TilemapComponent>())
		{
			const auto& tilemap = m_Registry.Get<TilemapComponent>(handle);
			float z = m_Registry.Get<TransformComponent>(handle).Translation.z;
			for (size_t layer = 0; layer < tilemap.Layers.size(); layer++)
			{
				if (!tilemap.Layers[layer].Visible)
					continue;
				items.push_back({ tilemap.Layers[layer].SortingLayer, z, DrawKind::TilemapLow, handle, static_cast<uint32_t>(layer) });
				items.push_back({ tilemap.Layers[layer].HighPrioritySortingLayer, z, DrawKind::TilemapHigh, handle, static_cast<uint32_t>(layer) });
			}
		}
		for (EntityHandle handle : m_Registry.View<MegaDriveComponent>())
		{
			const auto& megaDrive = m_Registry.Get<MegaDriveComponent>(handle);
			items.push_back({ megaDrive.SortingLayer, m_Registry.Get<TransformComponent>(handle).Translation.z, DrawKind::MegaDrive, handle, 0 });
		}

		// Stable: entities on the same layer and depth keep their creation order.
		std::stable_sort(items.begin(), items.end(), [](const DrawItem& a, const DrawItem& b)
		{
			if (a.Layer != b.Layer)
				return a.Layer < b.Layer;
			return a.Z < b.Z;
		});

		Renderer2D::BeginScene(viewProjection);

		bool lastWasCircle = false;
		for (const DrawItem& item : items)
		{
			// Quads and circles are batched separately, so flush when switching to keep draw order.
			bool isCircle = item.Kind == DrawKind::Circle;
			if (isCircle != lastWasCircle)
				Renderer2D::Flush();
			lastWasCircle = isCircle;

			const auto& transform = m_Registry.Get<TransformComponent>(item.Entity);
			int entityID = static_cast<int>(item.Entity);

			switch (item.Kind)
			{
				case DrawKind::Sprite:
				{
					auto& sprite = m_Registry.Get<SpriteRendererComponent>(item.Entity);
					ResolveSprite(sprite);

					SpriteDrawParams params;
					params.Texture = sprite.Texture;
					params.Color = sprite.Color;
					params.TilingFactor = sprite.TilingFactor;
					params.FlipX = sprite.FlipX;
					params.FlipY = sprite.FlipY;
					params.PaletteRow = sprite.PaletteRow;
					params.EntityID = entityID;
					if (sprite.Texture && sprite.SourceRect.z > 0.0f && sprite.SourceRect.w > 0.0f)
						SetSourceRectTexCoords(params, sprite.SourceRect, sprite.Texture);
					if (sprite.Texture && sprite.Texture->GetSpecification().Format == ImageFormat::R8)
						Renderer2D::SetPalette(sprite.PaletteAsset);

					Renderer2D::DrawSprite(transform.GetTransform(), params);
					break;
				}
				case DrawKind::Circle:
				{
					const auto& circle = m_Registry.Get<CircleRendererComponent>(item.Entity);
					Renderer2D::DrawCircle(transform.GetTransform(), circle.Color, circle.Thickness, circle.Fade, entityID);
					break;
				}
				case DrawKind::Text:
				{
					const auto& text = m_Registry.Get<TextComponent>(item.Entity);
					Renderer2D::DrawString(text.Text, transform.GetTransform(), text.Color, entityID);
					break;
				}
				case DrawKind::TilemapLow:
				case DrawKind::TilemapHigh:
				{
					auto& tilemap = m_Registry.Get<TilemapComponent>(item.Entity);
					ResolveTilemap(tilemap);
					DrawTilemapLayer(viewProjection, item.Entity, transform, tilemap, item.Index, item.Kind == DrawKind::TilemapHigh);
					break;
				}
				case DrawKind::MegaDrive:
				{
					const auto& megaDrive = m_Registry.Get<MegaDriveComponent>(item.Entity);
					SpriteDrawParams params;
					params.EntityID = entityID;
					if (megaDrive.Display)
					{
						params.Texture = megaDrive.Display;
					}
					else
					{
						// No program loaded: show where the screen will be.
						params.Color = { 0.0f, 0.0f, 0.0f, 1.0f };
					}
					Renderer2D::DrawSprite(transform.GetTransform(), params);
					break;
				}
			}
		}

		Renderer2D::EndScene();
	}

	void Scene::DrawTilemapLayer(const glm::mat4& viewProjection, EntityHandle entity, const TransformComponent& transform, TilemapComponent& tilemap, size_t layerIndex, bool highPriority)
	{
		const TilemapLayer& layer = tilemap.Layers[layerIndex];
		if (!tilemap.Tileset || layer.Width == 0 || layer.Height == 0 || layer.Tiles.size() != static_cast<size_t>(layer.Width) * layer.Height)
			return;

		const float tileWidth = static_cast<float>(tilemap.TileWidth);
		const float tileHeight = static_cast<float>(tilemap.TileHeight);
		const float unitsPerPixel = 1.0f / tilemap.PixelsPerUnit;
		const uint32_t tilesetColumns = tilemap.Tileset->GetWidth() / tilemap.TileWidth;
		const uint32_t tilesetRows = tilemap.Tileset->GetHeight() / tilemap.TileHeight;
		if (tilesetColumns == 0 || tilesetRows == 0)
			return;

		const glm::mat4 mapTransform = transform.GetTransform();

		// Find the part of the layer the camera can see: bring the corners of the view into the
		// map's pixel space (x right, y down from the map's top-left corner).
		const glm::mat4 screenToMap = glm::inverse(viewProjection * mapTransform);
		float minX = std::numeric_limits<float>::max(), minY = std::numeric_limits<float>::max();
		float maxX = std::numeric_limits<float>::lowest(), maxY = std::numeric_limits<float>::lowest();
		for (const glm::vec2& corner : { glm::vec2(-1.0f, -1.0f), glm::vec2(1.0f, -1.0f), glm::vec2(1.0f, 1.0f), glm::vec2(-1.0f, 1.0f) })
		{
			glm::vec4 local = screenToMap * glm::vec4(corner, 0.0f, 1.0f);
			float pixelX = local.x * tilemap.PixelsPerUnit + layer.Scroll.x;
			float pixelY = -local.y * tilemap.PixelsPerUnit + layer.Scroll.y;
			minX = std::min(minX, pixelX);
			maxX = std::max(maxX, pixelX);
			minY = std::min(minY, pixelY);
			maxY = std::max(maxY, pixelY);
		}
		if (!std::isfinite(minX) || !std::isfinite(maxX) || !std::isfinite(minY) || !std::isfinite(maxY))
			return;

		int64_t firstColumn = static_cast<int64_t>(std::floor(minX / tileWidth));
		int64_t lastColumn = static_cast<int64_t>(std::floor(maxX / tileWidth));
		int64_t firstRow = static_cast<int64_t>(std::floor(minY / tileHeight));
		int64_t lastRow = static_cast<int64_t>(std::floor(maxY / tileHeight));

		if (!layer.Wrap)
		{
			firstColumn = std::max<int64_t>(firstColumn, 0);
			firstRow = std::max<int64_t>(firstRow, 0);
			lastColumn = std::min<int64_t>(lastColumn, static_cast<int64_t>(layer.Width) - 1);
			lastRow = std::min<int64_t>(lastRow, static_cast<int64_t>(layer.Height) - 1);
		}
		lastColumn = std::min(lastColumn, firstColumn + c_MaxVisibleTilesPerAxis - 1);
		lastRow = std::min(lastRow, firstRow + c_MaxVisibleTilesPerAxis - 1);

		const bool indexed = tilemap.Tileset->GetSpecification().Format == ImageFormat::R8;
		if (indexed)
			Renderer2D::SetPalette(tilemap.PaletteAsset);

		const glm::vec2 texelSize(1.0f / static_cast<float>(tilemap.Tileset->GetWidth()), 1.0f / static_cast<float>(tilemap.Tileset->GetHeight()));

		for (int64_t row = firstRow; row <= lastRow; row++)
		{
			for (int64_t column = firstColumn; column <= lastColumn; column++)
			{
				// Wrapped layers repeat: fold the cell back into the layer.
				int64_t cellX = ((column % layer.Width) + layer.Width) % layer.Width;
				int64_t cellY = ((row % layer.Height) + layer.Height) % layer.Height;
				uint32_t tile = layer.Tiles[static_cast<size_t>(cellY) * layer.Width + static_cast<size_t>(cellX)];

				uint32_t tileNumber = tile & Tile::IndexMask;
				if (tileNumber == 0 || ((tile & Tile::Priority) != 0) != highPriority)
					continue;
				tileNumber--;
				if (tileNumber >= tilesetColumns * tilesetRows)
					continue;

				float pixelX = static_cast<float>(column) * tileWidth - layer.Scroll.x;
				float pixelY = static_cast<float>(row) * tileHeight - layer.Scroll.y;

				// Centre of the tile in map-local world units (y up).
				glm::vec3 center((pixelX + tileWidth * 0.5f) * unitsPerPixel, -(pixelY + tileHeight * 0.5f) * unitsPerPixel, 0.0f);
				glm::mat4 tileTransform = mapTransform * glm::translate(glm::mat4(1.0f), center)
					* glm::scale(glm::mat4(1.0f), { tileWidth * unitsPerPixel, tileHeight * unitsPerPixel, 1.0f });

				glm::vec2 min(static_cast<float>(tileNumber % tilesetColumns) * tileWidth * texelSize.x, static_cast<float>(tileNumber / tilesetColumns) * tileHeight * texelSize.y);
				glm::vec2 max = min + glm::vec2(tileWidth * texelSize.x, tileHeight * texelSize.y);

				SpriteDrawParams params;
				params.Texture = tilemap.Tileset;
				params.TexCoords[0] = { min.x, min.y };
				params.TexCoords[1] = { max.x, min.y };
				params.TexCoords[2] = { max.x, max.y };
				params.TexCoords[3] = { min.x, max.y };
				params.FlipX = (tile & Tile::FlipX) != 0;
				params.FlipY = (tile & Tile::FlipY) != 0;
				params.PaletteRow = static_cast<int32_t>((tile & Tile::PaletteMask) >> Tile::PaletteShift);
				params.EntityID = static_cast<int>(entity);
				Renderer2D::DrawSprite(tileTransform, params);
			}
		}
	}

	void Scene::OnCameraAdded(CameraComponent& component)
	{
		if (m_ViewportWidth > 0 && m_ViewportHeight > 0)
			component.Camera.SetViewportSize(m_ViewportWidth, m_ViewportHeight);
	}

	void Scene::OnRigidbodyRemoved(EntityHandle entity)
	{
		if (m_PhysicsWorld)
			m_PhysicsWorld->DestroyBody(entity);
	}

	void Scene::OnScriptRemoved(EntityHandle entity)
	{
		if (m_ScriptEngine)
			m_ScriptEngine->DestroyEntity({ entity, this });
	}

	void Scene::OnAudioSourceRemoved(EntityHandle entity)
	{
		auto& source = m_Registry.Get<AudioSourceComponent>(entity);
		AudioEngine::Stop(source.Voice);
		source.Voice = 0;
	}

}
