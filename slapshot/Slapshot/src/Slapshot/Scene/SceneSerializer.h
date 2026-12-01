#pragma once

#include "Slapshot/Scene/Entity.h"
#include "Slapshot/Scene/Scene.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <string>

namespace Slapshot {

	// Reads and writes scenes (`.sscene`) and prefabs (`.ssprefab`) as JSON text.
	class SceneSerializer
	{
	public:
		static constexpr const char* SceneExtension = ".sscene";
		static constexpr const char* PrefabExtension = ".ssprefab";
		// Format version written to files. Files with a newer version are rejected.
		static constexpr uint32_t FormatVersion = 1;

		SceneSerializer(const Ref<Scene>& scene);

		[[nodiscard]] bool Serialize(const std::filesystem::path& filepath) const;
		// Replaces nothing: entities are added to the scene the serializer was created with, so
		// pass an empty scene to load a file. On failure the scene may be partially filled and
		// `GetError()` describes the problem.
		[[nodiscard]] bool Deserialize(const std::filesystem::path& filepath);

		nlohmann::json SerializeToJson() const;
		[[nodiscard]] bool DeserializeFromJson(const nlohmann::json& json);

		const std::string& GetError() const { return m_Error; }

		// One entity with all of its components, as stored in scene and prefab files.
		static nlohmann::json SerializeEntity(Entity entity);
		// Creates an entity in `scene` from JSON. When `keepUUID` is false a new UUID is assigned.
		static Entity DeserializeEntity(Scene& scene, const nlohmann::json& json, bool keepUUID, std::string& error);

		[[nodiscard]] static bool SavePrefab(Entity entity, const std::filesystem::path& filepath);
		// `assetPath` is relative to the project's asset directory.
		static Entity InstantiatePrefab(Scene& scene, const std::string& assetPath);
	private:
		Ref<Scene> m_Scene;
		std::string m_Error;
	};

}
