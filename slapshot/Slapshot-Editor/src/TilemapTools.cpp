#include "TilemapTools.h"

#include <cmath>

namespace Slapshot {

	std::optional<glm::uvec2> TilemapCellAt(const TransformComponent& transform, const TilemapComponent& tilemap, size_t layerIndex, const glm::vec2& world)
	{
		if (layerIndex >= tilemap.Layers.size() || tilemap.TileWidth == 0 || tilemap.TileHeight == 0 || !(tilemap.PixelsPerUnit > 0.0f))
			return std::nullopt;
		const TilemapLayer& layer = tilemap.Layers[layerIndex];
		if (layer.Width == 0 || layer.Height == 0)
			return std::nullopt;

		// Into the map's local space, then into its pixels (x right, y down from the top-left).
		glm::vec4 local = glm::inverse(transform.GetTransform()) * glm::vec4(world, 0.0f, 1.0f);
		float pixelX = local.x * tilemap.PixelsPerUnit + layer.Scroll.x;
		float pixelY = -local.y * tilemap.PixelsPerUnit + layer.Scroll.y;
		if (!std::isfinite(pixelX) || !std::isfinite(pixelY))
			return std::nullopt;

		int64_t column = static_cast<int64_t>(std::floor(pixelX / static_cast<float>(tilemap.TileWidth)));
		int64_t row = static_cast<int64_t>(std::floor(pixelY / static_cast<float>(tilemap.TileHeight)));
		if (layer.Wrap)
		{
			column = ((column % layer.Width) + layer.Width) % layer.Width;
			row = ((row % layer.Height) + layer.Height) % layer.Height;
		}
		if (column < 0 || row < 0 || column >= layer.Width || row >= layer.Height)
			return std::nullopt;
		return glm::uvec2(static_cast<uint32_t>(column), static_cast<uint32_t>(row));
	}

}
