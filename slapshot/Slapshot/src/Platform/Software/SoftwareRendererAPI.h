#pragma once

#include "Platform/Software/SoftwareFramebuffer.h"
#include "Slapshot/Renderer/RendererAPI.h"

namespace Slapshot {

	// A CPU rasterizer that implements the same drawing contract as the Metal back end. It is the
	// reference renderer for tests and the renderer of the headless platform.
	//
	// Rules shared with the GPU: pixel centres are at half-integer coordinates, triangles use the
	// top-left fill rule, blending is straight alpha (src.a, 1 - src.a), and fully transparent
	// fragments are discarded (they do not write an entity id).
	class SoftwareRendererAPI : public RendererAPI
	{
	public:
		void Init() override;
		void SetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height) override;
		void SetClearColor(const glm::vec4& color) override;
		void Clear() override;

		void DrawQuads(const QuadBatch& batch) override;
		void DrawCircles(const CircleBatch& batch) override;
		void DrawLines(const LineBatch& batch) override;
		void DrawUI(const UIDrawCommand& command) override;

		void Blit(const Ref<Texture2D>& source, const PixelRect& rect, TextureFilter filter, const PostProcessSettings& settings) override;

		// Target management, used by SoftwareFramebuffer and SoftwareContext.
		static void SetBackbuffer(Image* backbuffer);
		static void BindTarget(const SoftwareRenderTarget& target);
		static void UnbindTargetIfBound(const Image* color);
		static void SetCurrentViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height);
	private:
		glm::vec4 m_ClearColor{ 0.0f, 0.0f, 0.0f, 1.0f };
	};

}
