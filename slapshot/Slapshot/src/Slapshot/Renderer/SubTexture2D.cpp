#include "Slapshot/Renderer/SubTexture2D.h"

namespace Slapshot {

	SubTexture2D::SubTexture2D(const Ref<Texture2D>& texture, const glm::vec2& min, const glm::vec2& max)
		: m_Texture(texture)
	{
		m_TexCoords[0] = { min.x, min.y };
		m_TexCoords[1] = { max.x, min.y };
		m_TexCoords[2] = { max.x, max.y };
		m_TexCoords[3] = { min.x, max.y };
	}

	Ref<SubTexture2D> SubTexture2D::CreateFromCoords(const Ref<Texture2D>& texture, const glm::vec2& coords, const glm::vec2& cellSize, const glm::vec2& spriteSize)
	{
		return CreateFromPixels(texture, { coords.x * cellSize.x, coords.y * cellSize.y, spriteSize.x * cellSize.x, spriteSize.y * cellSize.y });
	}

	Ref<SubTexture2D> SubTexture2D::CreateFromPixels(const Ref<Texture2D>& texture, const glm::vec4& rect)
	{
		SS_CORE_ASSERT(texture, "SubTexture2D needs a texture");
		glm::vec2 size = { static_cast<float>(texture->GetWidth()), static_cast<float>(texture->GetHeight()) };
		glm::vec2 min = { rect.x / size.x, rect.y / size.y };
		glm::vec2 max = { (rect.x + rect.z) / size.x, (rect.y + rect.w) / size.y };
		return CreateRef<SubTexture2D>(texture, min, max);
	}

}
