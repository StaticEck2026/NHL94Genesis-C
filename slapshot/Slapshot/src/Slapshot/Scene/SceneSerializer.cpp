#include "Slapshot/Core/JsonUtils.h"
#include "Slapshot/Scene/SceneSerializer.h"

#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/Project/AssetManager.h"
#include "Slapshot/Scene/ComponentRegistry.h"

#include <cmath>

namespace Slapshot {

	namespace {

		using Json = nlohmann::json;

		const char* ScaleModeToString(ScaleMode mode)
		{
			switch (mode)
			{
				case ScaleMode::IntegerScale: return "IntegerScale";
				case ScaleMode::Fit:          return "Fit";
				case ScaleMode::Stretch:      return "Stretch";
			}
			return "IntegerScale";
		}

		bool ReadFloat(const Json& object, const char* key, float& value)
		{
			if (!object.contains(key))
				return true;
			if (!object[key].is_number() || !std::isfinite(object[key].get<double>()))
				return false;
			value = object[key].get<float>();
			return true;
		}

		bool ReadBool(const Json& object, const char* key, bool& value)
		{
			if (!object.contains(key))
				return true;
			if (!object[key].is_boolean())
				return false;
			value = object[key].get<bool>();
			return true;
		}

		template<glm::length_t N>
		bool ReadVector(const Json& object, const char* key, glm::vec<N, float>& value)
		{
			if (!object.contains(key))
				return true;
			const Json& node = object[key];
			if (!node.is_array() || node.size() != static_cast<size_t>(N))
				return false;
			glm::vec<N, float> parsed;
			for (glm::length_t i = 0; i < N; i++)
			{
				if (!node[static_cast<size_t>(i)].is_number() || !std::isfinite(node[static_cast<size_t>(i)].get<double>()))
					return false;
				parsed[i] = node[static_cast<size_t>(i)].get<float>();
			}
			value = parsed;
			return true;
		}

		Json SerializeSettings(const SceneSettings& settings)
		{
			const PostProcessSettings& post = settings.PostProcess;
			return {
				{ "ClearColor", { settings.ClearColor.r, settings.ClearColor.g, settings.ClearColor.b, settings.ClearColor.a } },
				{ "Gravity", { settings.Gravity.x, settings.Gravity.y } },
				{ "PixelPerfect", settings.PixelPerfect },
				{ "ReferenceWidth", settings.ReferenceWidth },
				{ "ReferenceHeight", settings.ReferenceHeight },
				{ "ScaleMode", ScaleModeToString(settings.Scale) },
				{ "PixelAspectRatio", settings.PixelAspectRatio },
				{ "PostProcess", {
					{ "CRTEnabled", post.CRTEnabled }, { "ScanlineIntensity", post.ScanlineIntensity },
					{ "MaskIntensity", post.MaskIntensity }, { "Vignette", post.Vignette },
					{ "BloomEnabled", post.BloomEnabled }, { "BloomThreshold", post.BloomThreshold },
					{ "BloomIntensity", post.BloomIntensity }, { "BloomRadius", post.BloomRadius } } }
			};
		}

		bool DeserializeSettings(const Json& json, SceneSettings& settings, std::string& error)
		{
			if (!json.is_object())
			{
				error = "Settings: expected an object";
				return false;
			}

			SceneSettings parsed = settings;
			bool ok = ReadVector(json, "ClearColor", parsed.ClearColor) && ReadVector(json, "Gravity", parsed.Gravity)
				&& ReadBool(json, "PixelPerfect", parsed.PixelPerfect) && ReadFloat(json, "PixelAspectRatio", parsed.PixelAspectRatio);

			for (auto [key, target] : { std::pair<const char*, uint32_t*>{ "ReferenceWidth", &parsed.ReferenceWidth }, { "ReferenceHeight", &parsed.ReferenceHeight } })
			{
				if (!json.contains(key))
					continue;
				auto value = GetNonNegativeInteger(json[key]);
				if (!value || *value == 0 || *value > 8192)
					ok = false;
				else
					*target = static_cast<uint32_t>(*value);
			}

			if (json.contains("ScaleMode"))
			{
				std::string mode = json["ScaleMode"].is_string() ? json["ScaleMode"].get<std::string>() : std::string();
				if (mode == "IntegerScale")
					parsed.Scale = ScaleMode::IntegerScale;
				else if (mode == "Fit")
					parsed.Scale = ScaleMode::Fit;
				else if (mode == "Stretch")
					parsed.Scale = ScaleMode::Stretch;
				else
					ok = false;
			}

			if (json.contains("PostProcess"))
			{
				const Json& post = json["PostProcess"];
				PostProcessSettings& target = parsed.PostProcess;
				ok = ok && post.is_object()
					&& ReadBool(post, "CRTEnabled", target.CRTEnabled) && ReadFloat(post, "ScanlineIntensity", target.ScanlineIntensity)
					&& ReadFloat(post, "MaskIntensity", target.MaskIntensity) && ReadFloat(post, "Vignette", target.Vignette)
					&& ReadBool(post, "BloomEnabled", target.BloomEnabled) && ReadFloat(post, "BloomThreshold", target.BloomThreshold)
					&& ReadFloat(post, "BloomIntensity", target.BloomIntensity) && ReadFloat(post, "BloomRadius", target.BloomRadius);
			}

			if (!ok || !(parsed.PixelAspectRatio > 0.0f))
			{
				error = "Settings: a field has the wrong type or is out of range";
				return false;
			}

			settings = parsed;
			return true;
		}

	}

	SceneSerializer::SceneSerializer(const Ref<Scene>& scene)
		: m_Scene(scene)
	{
	}

	nlohmann::json SceneSerializer::SerializeEntity(Entity entity)
	{
		SS_CORE_ASSERT(entity.HasComponent<IDComponent>());

		Json components = Json::object();
		for (const ComponentInfo& info : ComponentRegistry::GetAll())
		{
			if (info.Has(entity))
				components[info.Name] = info.Serialize(entity);
		}

		// UUIDs are written as strings: JSON numbers cannot hold 64 bits exactly in every tool.
		return {
			{ "Entity", std::to_string(static_cast<uint64_t>(entity.GetUUID())) },
			{ "Name", entity.GetName() },
			{ "Components", std::move(components) }
		};
	}

	Entity SceneSerializer::DeserializeEntity(Scene& scene, const nlohmann::json& json, bool keepUUID, std::string& error)
	{
		if (!json.is_object())
		{
			error = "an entity must be an object";
			return {};
		}

		uint64_t uuid = 0;
		if (keepUUID && json.contains("Entity"))
		{
			const Json& id = json["Entity"];
			if (id.is_string())
			{
				try
				{
					uuid = std::stoull(id.get<std::string>());
				}
				catch (const std::exception&)
				{
					error = "\"Entity\" is not a valid id";
					return {};
				}
			}
			else if (auto value = GetNonNegativeInteger(id))
			{
				uuid = *value;
			}
			else
			{
				error = "\"Entity\" is not a valid id";
				return {};
			}
		}

		std::string name;
		if (json.contains("Name"))
		{
			if (!json["Name"].is_string())
			{
				error = "\"Name\" must be a string";
				return {};
			}
			name = json["Name"].get<std::string>();
		}

		Entity entity = keepUUID ? scene.CreateEntityWithUUID(uuid, name) : scene.CreateEntity(name);
		if (!entity)
		{
			error = "the scene cannot hold more entities";
			return {};
		}

		if (!json.contains("Components"))
			return entity;

		const Json& components = json["Components"];
		if (!components.is_object())
		{
			error = std::format("entity '{}': \"Components\" must be an object", name);
			scene.DestroyEntity(entity);
			return {};
		}

		for (auto it = components.begin(); it != components.end(); ++it)
		{
			const ComponentInfo* info = ComponentRegistry::Find(it.key());
			if (!info)
			{
				error = std::format("entity '{}': unknown component '{}'", name, it.key());
				scene.DestroyEntity(entity);
				return {};
			}

			info->Add(entity);
			std::string componentError;
			if (!info->Deserialize(entity, it.value(), componentError))
			{
				error = std::format("entity '{}': {}", name, componentError);
				scene.DestroyEntity(entity);
				return {};
			}
		}

		return entity;
	}

	nlohmann::json SceneSerializer::SerializeToJson() const
	{
		Json entities = Json::array();
		for (Entity entity : m_Scene->GetAllEntities())
			entities.push_back(SerializeEntity(entity));

		return {
			{ "Version", FormatVersion },
			{ "Scene", m_Scene->GetName() },
			{ "Settings", SerializeSettings(m_Scene->GetSettings()) },
			{ "Entities", std::move(entities) }
		};
	}

	bool SceneSerializer::Serialize(const std::filesystem::path& filepath) const
	{
		return FileSystem::WriteText(filepath, SerializeToJson().dump(1, '\t'));
	}

	bool SceneSerializer::DeserializeFromJson(const nlohmann::json& json)
	{
		m_Error.clear();

		if (!json.is_object() || !json.contains("Scene"))
		{
			m_Error = "not a Slapshot scene: the top-level object needs a \"Scene\" name";
			return false;
		}

		if (json.contains("Version"))
		{
			auto version = GetNonNegativeInteger(json["Version"]);
			if (!version || *version > FormatVersion)
			{
				m_Error = std::format("the scene was saved by a newer version of Slapshot (format {})", json["Version"].dump());
				return false;
			}
		}

		if (json["Scene"].is_string())
			m_Scene->SetName(json["Scene"].get<std::string>());

		if (json.contains("Settings") && !DeserializeSettings(json["Settings"], m_Scene->GetSettings(), m_Error))
			return false;

		if (!json.contains("Entities"))
			return true;
		if (!json["Entities"].is_array())
		{
			m_Error = "\"Entities\" must be an array";
			return false;
		}

		for (const Json& entityJson : json["Entities"])
		{
			if (!DeserializeEntity(*m_Scene, entityJson, true, m_Error))
				return false;
		}
		return true;
	}

	bool SceneSerializer::Deserialize(const std::filesystem::path& filepath)
	{
		auto text = FileSystem::ReadText(filepath);
		if (!text)
		{
			m_Error = std::format("could not read '{}'", filepath.string());
			return false;
		}

		Json json = Json::parse(*text, nullptr, false);
		if (json.is_discarded())
		{
			m_Error = std::format("'{}' is not valid JSON", filepath.string());
			return false;
		}

		if (!DeserializeFromJson(json))
		{
			m_Error = std::format("'{}': {}", filepath.string(), m_Error);
			return false;
		}
		return true;
	}

	bool SceneSerializer::SavePrefab(Entity entity, const std::filesystem::path& filepath)
	{
		if (!entity)
			return false;

		Json json = { { "Version", FormatVersion }, { "Prefab", SerializeEntity(entity) } };
		return FileSystem::WriteText(filepath, json.dump(1, '\t'));
	}

	Entity SceneSerializer::InstantiatePrefab(Scene& scene, const std::string& assetPath)
	{
		auto text = AssetManager::ReadText(assetPath);
		if (!text)
		{
			SS_CORE_ERROR("Could not read prefab '{}'", assetPath);
			return {};
		}

		Json json = Json::parse(*text, nullptr, false);
		if (json.is_discarded() || !json.is_object() || !json.contains("Prefab"))
		{
			SS_CORE_ERROR("'{}' is not a Slapshot prefab", assetPath);
			return {};
		}

		std::string error;
		Entity entity = DeserializeEntity(scene, json["Prefab"], false, error);
		if (!entity)
			SS_CORE_ERROR("Prefab '{}': {}", assetPath, error);
		return entity;
	}

}
