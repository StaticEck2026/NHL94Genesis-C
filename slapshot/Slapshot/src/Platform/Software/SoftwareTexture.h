#pragma once

#include "Slapshot/Renderer/Texture.h"

#include <glm/glm.hpp>

namespace Slapshot {

	// CPU texture used by the software renderer.
	class SoftwareTexture2D : public Texture2D
	{
	public:
		SoftwareTexture2D(const TextureSpecification& specification);

		const TextureSpecification& GetSpecification() const override { return m_Specification; }

		uint32_t GetWidth() const override { return m_Specification.Width; }
		uint32_t GetHeight() const override { return m_Specification.Height; }
		uint64_t GetRendererID() const override { return m_RendererID; }

		const std::filesystem::path& GetPath() const override { return m_Path; }
		void SetPath(const std::filesystem::path& path) { m_Path = path; }

		void SetData(std::span<const uint8_t> data) override;
		bool IsLoaded() const override { return m_IsLoaded; }

		bool operator==(const Texture& other) const override
		{
			return m_RendererID == other.GetRendererID();
		}

		void Resize(uint32_t width, uint32_t height);

		// RGBA8 textures expose their storage as an Image so render targets can be drawn into directly.
		Image& GetImage() { return m_Image; }
		const Image& GetImage() const { return m_Image; }
		// R8 textures: one index byte per pixel.
		const std::vector<uint8_t>& GetIndices() const { return m_Indices; }

		// Samples as straight-alpha RGBA in 0..1. `u`, `v` are normalized; v = 0 is the top row.
		glm::vec4 Sample(float u, float v) const;
		// Nearest index lookup for R8 textures.
		uint8_t SampleIndex(float u, float v) const;
		// Texel fetch with the wrap mode applied.
		uint32_t Fetch(int32_t x, int32_t y) const;
	private:
		int32_t WrapCoordinate(int32_t value, int32_t size) const;
	private:
		TextureSpecification m_Specification;
		std::filesystem::path m_Path;
		uint64_t m_RendererID;
		bool m_IsLoaded = false;
		Image m_Image;
		std::vector<uint8_t> m_Indices;
	};

}
