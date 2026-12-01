#pragma once

// Internal to the Metal back end (Objective-C++ only).

#include "Platform/Metal/MetalDevice.h"
#include "Slapshot/Renderer/Framebuffer.h"
#include "Slapshot/Renderer/Texture.h"

namespace Slapshot {

	class MetalTexture2D : public Texture2D
	{
	public:
		explicit MetalTexture2D(const TextureSpecification& specification);

		const TextureSpecification& GetSpecification() const override { return m_Specification; }
		uint32_t GetWidth() const override { return m_Specification.Width; }
		uint32_t GetHeight() const override { return m_Specification.Height; }
		uint64_t GetRendererID() const override { return m_RendererID; }
		const std::filesystem::path& GetPath() const override { return m_Path; }
		void SetData(std::span<const uint8_t> data) override;
		bool IsLoaded() const override { return m_IsLoaded; }
		bool operator==(const Texture& other) const override { return m_RendererID == other.GetRendererID(); }

		id<MTLTexture> GetTexture() const { return m_Texture; }
		// Recreates the storage (contents are lost).
		void Resize(uint32_t width, uint32_t height, bool renderTarget);
	private:
		TextureSpecification m_Specification;
		std::filesystem::path m_Path;
		uint64_t m_RendererID;
		bool m_IsLoaded = false;
		id<MTLTexture> m_Texture = nil;
	};

	class MetalFramebuffer : public Framebuffer
	{
	public:
		explicit MetalFramebuffer(const FramebufferSpecification& specification);
		~MetalFramebuffer() override;

		void Bind() override;
		void Unbind() override;
		void Resize(uint32_t width, uint32_t height) override;
		int ReadEntityID(int x, int y) override;
		void ClearEntityIDs(int value) override;
		Image ReadColor() override;
		Ref<Texture2D> GetColorAttachment() const override { return m_Color; }
		const FramebufferSpecification& GetSpecification() const override { return m_Specification; }
	private:
		void Invalidate();
	private:
		FramebufferSpecification m_Specification;
		Ref<MetalTexture2D> m_Color;
		id<MTLTexture> m_EntityIDs = nil;
	};

}
