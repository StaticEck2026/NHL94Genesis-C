#pragma once

#include "Slapshot/Scene/Entity.h"

#include <nlohmann/json.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace Slapshot {

	// Describes one component type by name so that the scene serializer, the scripting API, the
	// editor and the agent tools can all create, inspect and modify components through one code
	// path. The JSON produced by Serialize is exactly what a scene file stores.
	struct ComponentInfo
	{
		// Name without the "Component" suffix, e.g. "SpriteRenderer".
		const char* Name;
		bool (*Has)(Entity entity);
		// Adds a default-constructed component; no-op when already present.
		void (*Add)(Entity entity);
		void (*Remove)(Entity entity);
		// Only valid when Has(entity).
		nlohmann::json (*Serialize)(Entity entity);
		// Applies the fields present in `json` to the existing component, leaving others unchanged.
		// On a type or range error nothing further is applied, `error` is set and false is returned.
		bool (*Deserialize)(Entity entity, const nlohmann::json& json, std::string& error);
		// Copies the component from one entity to another (possibly in another scene).
		void (*Copy)(Entity source, Entity destination);
	};

	class ComponentRegistry
	{
	public:
		static const std::vector<ComponentInfo>& GetAll();
		static const ComponentInfo* Find(std::string_view name);
	};

}
