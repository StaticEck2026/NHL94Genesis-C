#pragma once

#include "Slapshot/Scene/Components.h"

#include <glm/glm.hpp>

#include <optional>

namespace Slapshot {

	// The cell of a tilemap layer under a world position (column, row from the top-left), taking
	// the map's transform and the layer's scroll into account. Wrapping layers fold the cell back
	// into the layer; other layers give nullopt outside it.
	std::optional<glm::uvec2> TilemapCellAt(const TransformComponent& transform, const TilemapComponent& tilemap, size_t layer, const glm::vec2& world);

}
