#pragma once

#include "Slapshot/Core/UUID.h"
#include "Slapshot/Scene/Components.h"
#include "Slapshot/Scene/Scene.h"

#include <type_traits>

namespace Slapshot {

	// A lightweight handle to an entity in a Scene. Cheap to copy; becomes invalid (operator bool
	// returns false) once the entity is destroyed.
	class Entity
	{
	public:
		Entity() = default;
		Entity(EntityHandle handle, Scene* scene);
		Entity(const Entity& other) = default;

		template<typename T, typename... Args>
		T& AddComponent(Args&&... args)
		{
			SS_CORE_ASSERT(!HasComponent<T>(), "Entity already has component!");
			T& component = m_Scene->m_Registry.Emplace<T>(m_EntityHandle, std::forward<Args>(args)...);
			m_Scene->OnComponentAdded<T>(m_EntityHandle, component);
			return component;
		}

		template<typename T, typename... Args>
		T& AddOrReplaceComponent(Args&&... args)
		{
			T& component = m_Scene->m_Registry.EmplaceOrReplace<T>(m_EntityHandle, std::forward<Args>(args)...);
			m_Scene->OnComponentAdded<T>(m_EntityHandle, component);
			return component;
		}

		template<typename T>
		T& GetComponent()
		{
			SS_CORE_ASSERT(HasComponent<T>(), "Entity does not have component!");
			return m_Scene->m_Registry.Get<T>(m_EntityHandle);
		}

		template<typename T>
		T* TryGetComponent()
		{
			return m_Scene ? m_Scene->m_Registry.TryGet<T>(m_EntityHandle) : nullptr;
		}

		template<typename T>
		bool HasComponent() const
		{
			return m_Scene && m_Scene->m_Registry.Has<T>(m_EntityHandle);
		}

		template<typename T>
		void RemoveComponent()
		{
			SS_CORE_ASSERT(HasComponent<T>(), "Entity does not have component!");
			m_Scene->OnComponentRemoved<T>(m_EntityHandle);
			m_Scene->m_Registry.Remove<T>(m_EntityHandle);
		}

		operator bool() const { return m_Scene && m_Scene->m_Registry.IsValid(m_EntityHandle); }
		operator EntityHandle() const { return m_EntityHandle; }

		UUID GetUUID() { return GetComponent<IDComponent>().ID; }
		const std::string& GetName() { return GetComponent<TagComponent>().Tag; }

		EntityHandle GetHandle() const { return m_EntityHandle; }
		Scene* GetScene() const { return m_Scene; }

		bool operator==(const Entity& other) const
		{
			return m_EntityHandle == other.m_EntityHandle && m_Scene == other.m_Scene;
		}

		bool operator!=(const Entity& other) const
		{
			return !(*this == other);
		}
	private:
		EntityHandle m_EntityHandle{ NullEntity };
		Scene* m_Scene = nullptr;
	};

	template<typename T>
	void Scene::OnComponentAdded(EntityHandle entity, T& component)
	{
		if constexpr (std::is_same_v<T, CameraComponent>)
			OnCameraAdded(component);
		else if constexpr (std::is_same_v<T, Rigidbody2DComponent> || std::is_same_v<T, BoxCollider2DComponent> || std::is_same_v<T, CircleCollider2DComponent>)
			MarkPhysicsDirty(entity);

		(void)entity;
		(void)component;
	}

	template<typename T>
	void Scene::OnComponentRemoved(EntityHandle entity)
	{
		if constexpr (std::is_same_v<T, Rigidbody2DComponent>)
			OnRigidbodyRemoved(entity);
		else if constexpr (std::is_same_v<T, BoxCollider2DComponent> || std::is_same_v<T, CircleCollider2DComponent>)
			MarkPhysicsDirty(entity);
		else if constexpr (std::is_same_v<T, ScriptComponent>)
			OnScriptRemoved(entity);
		else if constexpr (std::is_same_v<T, AudioSourceComponent>)
			OnAudioSourceRemoved(entity);
		else if constexpr (std::is_same_v<T, MegaDriveComponent>)
			OnMegaDriveRemoved(entity);

		(void)entity;
	}

}
