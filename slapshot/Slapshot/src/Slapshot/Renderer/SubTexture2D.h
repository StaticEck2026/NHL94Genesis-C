#pragma once

#include "Slapshot/Renderer/Texture.h"

#include <glm/glm.hpp>

namespace Slapshot {

	// A rectangle of a texture (one cell of a sprite sheet). Texture coordinates have their origin
	// at the top-left of the image, v growing downward.
	class SubTexture2D
	{
	public:
		SubTexture2D(const Ref<Texture2D>& texture, const glm::vec2& min, const glm::vec2& max);

		const Ref<Texture2D>& GetTexture() const { return m_Texture; }
		// Order: top-left, top-right, bottom-right, bottom-left.
		const glm::vec2* GetTexCoords() const { return m_TexCoords; }

		// `coords` is the cell index (column, row from the top), `cellSize` in pixels, `spriteSize` in cells.
		static Ref<SubTexture2D> CreateFromCoords(const Ref<Texture2D>& texture, const glm::vec2& coords, const glm::vec2& cellSize, const glm::vec2& spriteSize = { 1, 1 });
		// A rectangle in pixels: x, y of the top-left corner, width, height.
		static Ref<SubTexture2D> CreateFromPixels(const Ref<Texture2D>& texture, const glm::vec4& rect);
	private:
		Ref<Texture2D> m_Texture;
		glm::vec2 m_TexCoords[4];
	};

}
