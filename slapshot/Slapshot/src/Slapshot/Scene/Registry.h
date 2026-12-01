#pragma once

#include "Slapshot/Core/Base.h"

#include <algorithm>
#include <limits>
#include <typeindex>
#include <unordered_map>
#include <vector>

namespace Slapshot {

	// Identifies an entity inside one Registry: a slot index plus a version that changes every
	// time the slot is reused, so stale handles are detected. Always non-negative when cast to
	// int, which lets the renderer store it in the entity-id attachment with -1 meaning "none".
	using EntityHandle = uint32_t;
	constexpr EntityHandle NullEntity = std::numeric_limits<EntityHandle>::max();

	// A small sparse-set entity-component store.
	//
	// Components live in one dense array per type. References returned by Get/Emplace are
	// invalidated when a component of the same type is added to or removed from any entity.
	// View() returns a snapshot of matching entities, so it is safe to create and destroy
	// entities and components while iterating its result.
	class Registry
	{
	public:
		static constexpr uint32_t IndexBits = 20;
		static constexpr uint32_t VersionBits = 11;
		static constexpr uint32_t IndexMask = (1u << IndexBits) - 1;
		static constexpr uint32_t VersionMask = (1u << VersionBits) - 1;
		static constexpr uint32_t MaxEntities = IndexMask;

		Registry() = default;
		Registry(const Registry&) = delete;
		Registry& operator=(const Registry&) = delete;

		// Returns NullEntity when MaxEntities are alive.
		EntityHandle Create()
		{
			uint32_t index;
			if (!m_FreeList.empty())
			{
				index = m_FreeList.back();
				m_FreeList.pop_back();
			}
			else
			{
				if (m_Versions.size() >= MaxEntities)
					return NullEntity;
				index = static_cast<uint32_t>(m_Versions.size());
				m_Versions.push_back(0);
				m_Alive.push_back(false);
			}
			m_Alive[index] = true;
			m_AliveCount++;
			return MakeHandle(index, m_Versions[index]);
		}

		void Destroy(EntityHandle entity)
		{
			if (!IsValid(entity))
				return;

			for (auto& [type, pool] : m_Pools)
				pool->Remove(entity);

			uint32_t index = GetIndex(entity);
			m_Alive[index] = false;
			m_Versions[index] = (m_Versions[index] + 1) & VersionMask;
			m_FreeList.push_back(index);
			m_AliveCount--;
		}

		bool IsValid(EntityHandle entity) const
		{
			uint32_t index = GetIndex(entity);
			return entity != NullEntity && index < m_Versions.size() && m_Alive[index] && m_Versions[index] == GetVersion(entity);
		}

		size_t GetAliveCount() const { return m_AliveCount; }

		template<typename T, typename... Args>
		T& Emplace(EntityHandle entity, Args&&... args)
		{
			SS_CORE_ASSERT(IsValid(entity), "Emplace on an invalid entity");
			return GetOrCreatePool<T>().Emplace(entity, std::forward<Args>(args)...);
		}

		template<typename T, typename... Args>
		T& EmplaceOrReplace(EntityHandle entity, Args&&... args)
		{
			SS_CORE_ASSERT(IsValid(entity), "EmplaceOrReplace on an invalid entity");
			Pool<T>& pool = GetOrCreatePool<T>();
			if (T* existing = pool.TryGet(entity))
			{
				*existing = T(std::forward<Args>(args)...);
				return *existing;
			}
			return pool.Emplace(entity, std::forward<Args>(args)...);
		}

		template<typename T>
		void Remove(EntityHandle entity)
		{
			if (Pool<T>* pool = FindPool<T>())
				pool->Remove(entity);
		}

		template<typename T>
		bool Has(EntityHandle entity) const
		{
			const Pool<T>* pool = FindPool<T>();
			return pool && IsValid(entity) && pool->Contains(entity);
		}

		template<typename T>
		T& Get(EntityHandle entity)
		{
			T* component = TryGet<T>(entity);
			SS_CORE_ASSERT(component, "Entity does not have the requested component");
			return *component;
		}

		template<typename T>
		T* TryGet(EntityHandle entity)
		{
			Pool<T>* pool = FindPool<T>();
			return pool && IsValid(entity) ? pool->TryGet(entity) : nullptr;
		}

		template<typename T>
		const T* TryGet(EntityHandle entity) const
		{
			const Pool<T>* pool = FindPool<T>();
			return pool && IsValid(entity) ? pool->TryGet(entity) : nullptr;
		}

		// Entities that have every listed component, in creation order of the first type's components.
		template<typename First, typename... Rest>
		std::vector<EntityHandle> View() const
		{
			std::vector<EntityHandle> result;
			const Pool<First>* pool = FindPool<First>();
			if (!pool)
				return result;

			result.reserve(pool->GetEntities().size());
			for (EntityHandle entity : pool->GetEntities())
			{
				if ((Has<Rest>(entity) && ...))
					result.push_back(entity);
			}
			return result;
		}

		// Every living entity, in slot order.
		std::vector<EntityHandle> GetAllEntities() const
		{
			std::vector<EntityHandle> result;
			result.reserve(m_AliveCount);
			for (uint32_t index = 0; index < m_Versions.size(); index++)
			{
				if (m_Alive[index])
					result.push_back(MakeHandle(index, m_Versions[index]));
			}
			return result;
		}

		void Clear()
		{
			m_Pools.clear();
			m_Versions.clear();
			m_Alive.clear();
			m_FreeList.clear();
			m_AliveCount = 0;
		}

		static uint32_t GetIndex(EntityHandle entity) { return entity & IndexMask; }
		static uint32_t GetVersion(EntityHandle entity) { return (entity >> IndexBits) & VersionMask; }
	private:
		static EntityHandle MakeHandle(uint32_t index, uint32_t version) { return (version << IndexBits) | index; }

		class PoolBase
		{
		public:
			virtual ~PoolBase() = default;
			virtual void Remove(EntityHandle entity) = 0;
		};

		template<typename T>
		class Pool : public PoolBase
		{
		public:
			template<typename... Args>
			T& Emplace(EntityHandle entity, Args&&... args)
			{
				SS_CORE_ASSERT(!Contains(entity), "Entity already has this component");
				uint32_t index = GetIndex(entity);
				if (index >= m_Sparse.size())
					m_Sparse.resize(static_cast<size_t>(index) + 1, c_Empty);
				m_Sparse[index] = static_cast<uint32_t>(m_Entities.size());
				m_Entities.push_back(entity);
				m_Components.emplace_back(std::forward<Args>(args)...);
				return m_Components.back();
			}

			void Remove(EntityHandle entity) override
			{
				if (!Contains(entity))
					return;

				// Swap with the last element to keep the arrays dense.
				uint32_t index = GetIndex(entity);
				uint32_t dense = m_Sparse[index];
				uint32_t last = static_cast<uint32_t>(m_Entities.size()) - 1;
				if (dense != last)
				{
					m_Components[dense] = std::move(m_Components[last]);
					m_Entities[dense] = m_Entities[last];
					m_Sparse[GetIndex(m_Entities[dense])] = dense;
				}
				m_Components.pop_back();
				m_Entities.pop_back();
				m_Sparse[index] = c_Empty;
			}

			bool Contains(EntityHandle entity) const
			{
				uint32_t index = GetIndex(entity);
				return index < m_Sparse.size() && m_Sparse[index] != c_Empty && m_Entities[m_Sparse[index]] == entity;
			}

			T* TryGet(EntityHandle entity)
			{
				return Contains(entity) ? &m_Components[m_Sparse[GetIndex(entity)]] : nullptr;
			}

			const T* TryGet(EntityHandle entity) const
			{
				return Contains(entity) ? &m_Components[m_Sparse[GetIndex(entity)]] : nullptr;
			}

			const std::vector<EntityHandle>& GetEntities() const { return m_Entities; }
		private:
			static constexpr uint32_t c_Empty = std::numeric_limits<uint32_t>::max();

			std::vector<uint32_t> m_Sparse;
			std::vector<EntityHandle> m_Entities;
			std::vector<T> m_Components;
		};

		template<typename T>
		Pool<T>& GetOrCreatePool()
		{
			auto it = m_Pools.find(std::type_index(typeid(T)));
			if (it == m_Pools.end())
				it = m_Pools.emplace(std::type_index(typeid(T)), CreateScope<Pool<T>>()).first;
			return static_cast<Pool<T>&>(*it->second);
		}

		template<typename T>
		Pool<T>* FindPool()
		{
			auto it = m_Pools.find(std::type_index(typeid(T)));
			return it != m_Pools.end() ? static_cast<Pool<T>*>(it->second.get()) : nullptr;
		}

		template<typename T>
		const Pool<T>* FindPool() const
		{
			auto it = m_Pools.find(std::type_index(typeid(T)));
			return it != m_Pools.end() ? static_cast<const Pool<T>*>(it->second.get()) : nullptr;
		}
	private:
		std::unordered_map<std::type_index, Scope<PoolBase>> m_Pools;
		std::vector<uint32_t> m_Versions;
		std::vector<bool> m_Alive;
		std::vector<uint32_t> m_FreeList;
		size_t m_AliveCount = 0;
	};

}
