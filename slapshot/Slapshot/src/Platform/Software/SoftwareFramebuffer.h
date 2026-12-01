#pragma once

#include "Platform/Software/SoftwareTexture.h"
#include "Slapshot/Renderer/Framebuffer.h"

namespace Slapshot {

	// What the software rasterizer draws into: a colour image and, optionally, an entity-id image.
	struct SoftwareRenderTarget
	{
		Image* Color = nullptr;
		std::vector<int32_t>* EntityIDs = nullptr;
	};

	class SoftwareFramebuffer : public Framebuffer
	{
	public:
		SoftwareFramebuffer(const FramebufferSpecification& spec);
		~SoftwareFramebuffer() override;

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
		Ref<SoftwareTexture2D> m_Color;
		std::vector<int32_t> m_EntityIDs;
	};

}
