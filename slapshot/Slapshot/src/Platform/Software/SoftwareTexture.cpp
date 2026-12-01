#include "Platform/Software/SoftwareTexture.h"

#include <atomic>
#include <cmath>
#include <cstring>

namespace Slapshot {

	namespace {

		std::atomic<uint64_t> s_NextRendererID{ 1 };

		glm::vec4 UnpackColor(uint32_t rgba)
		{
			constexpr float scale = 1.0f / 255.0f;
			return {
				static_cast<float>(rgba & 0xFF) * scale,
				static_cast<float>((rgba >> 8) & 0xFF) * scale,
				static_cast<float>((rgba >> 16) & 0xFF) * scale,
				static_cast<float>((rgba >> 24) & 0xFF) * scale
			};
		}

	}

	SoftwareTexture2D::SoftwareTexture2D(const TextureSpecification& specification)
		: m_Specification(specification), m_RendererID(s_NextRendererID++)
	{
		SS_CORE_ASSERT(specification.Format != ImageFormat::None, "Texture needs a format");
		Resize(specification.Width, specification.Height);
	}

	void SoftwareTexture2D::Resize(uint32_t width, uint32_t height)
	{
		m_Specification.Width = width;
		m_Specification.Height = height;
		if (m_Specification.Format == ImageFormat::RGBA8)
			m_Image = Image(width, height, 0);
		else
			m_Indices.assign(static_cast<size_t>(width) * height, 0);
	}

	void SoftwareTexture2D::SetData(std::span<const uint8_t> data)
	{
		size_t expected = static_cast<size_t>(m_Specification.Width) * m_Specification.Height * GetBytesPerPixel(m_Specification.Format);
		if (data.size() != expected)
		{
			SS_CORE_ERROR("Texture data is {} bytes but the texture needs {}", data.size(), expected);
			return;
		}

		if (m_Specification.Format == ImageFormat::RGBA8)
			std::memcpy(m_Image.Pixels.data(), data.data(), expected);
		else
			std::memcpy(m_Indices.data(), data.data(), expected);
		m_IsLoaded = true;
	}

	int32_t SoftwareTexture2D::WrapCoordinate(int32_t value, int32_t size) const
	{
		if (m_Specification.Wrap == TextureWrap::Repeat)
		{
			value %= size;
			return value < 0 ? value + size : value;
		}
		return value < 0 ? 0 : (value >= size ? size - 1 : value);
	}

	uint32_t SoftwareTexture2D::Fetch(int32_t x, int32_t y) const
	{
		x = WrapCoordinate(x, static_cast<int32_t>(m_Specification.Width));
		y = WrapCoordinate(y, static_cast<int32_t>(m_Specification.Height));
		uint32_t value;
		std::memcpy(&value, &m_Image.Pixels[(static_cast<size_t>(y) * m_Specification.Width + x) * 4], 4);
		return value;
	}

	glm::vec4 SoftwareTexture2D::Sample(float u, float v) const
	{
		if (m_Specification.Format != ImageFormat::RGBA8 || m_Specification.Width == 0 || m_Specification.Height == 0)
			return glm::vec4(1.0f);

		float x = u * static_cast<float>(m_Specification.Width);
		float y = v * static_cast<float>(m_Specification.Height);

		if (m_Specification.Filter == TextureFilter::Nearest)
			return UnpackColor(Fetch(static_cast<int32_t>(std::floor(x)), static_cast<int32_t>(std::floor(y))));

		// Bilinear: texel centres sit at half-integer coordinates.
		x -= 0.5f;
		y -= 0.5f;
		float floorX = std::floor(x);
		float floorY = std::floor(y);
		float fractionX = x - floorX;
		float fractionY = y - floorY;
		int32_t x0 = static_cast<int32_t>(floorX);
		int32_t y0 = static_cast<int32_t>(floorY);

		glm::vec4 top = glm::mix(UnpackColor(Fetch(x0, y0)), UnpackColor(Fetch(x0 + 1, y0)), fractionX);
		glm::vec4 bottom = glm::mix(UnpackColor(Fetch(x0, y0 + 1)), UnpackColor(Fetch(x0 + 1, y0 + 1)), fractionX);
		return glm::mix(top, bottom, fractionY);
	}

	uint8_t SoftwareTexture2D::SampleIndex(float u, float v) const
	{
		if (m_Specification.Format != ImageFormat::R8 || m_Indices.empty())
			return 0;
		int32_t x = WrapCoordinate(static_cast<int32_t>(std::floor(u * static_cast<float>(m_Specification.Width))), static_cast<int32_t>(m_Specification.Width));
		int32_t y = WrapCoordinate(static_cast<int32_t>(std::floor(v * static_cast<float>(m_Specification.Height))), static_cast<int32_t>(m_Specification.Height));
		return m_Indices[static_cast<size_t>(y) * m_Specification.Width + x];
	}

}
