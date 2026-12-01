#pragma once

// Internal to the Metal back end (Objective-C++ only).

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include "Slapshot/Renderer/Image.h"

#include <glm/glm.hpp>

#include <vector>

namespace Slapshot {

	// Where draw calls go: a framebuffer's attachments, or the window's drawable.
	struct MetalTarget
	{
		id<MTLTexture> Color = nil;
		// Entity ids (R32Sint); nil for the window.
		id<MTLTexture> EntityIDs = nil;
		bool IsBackbuffer = false;
	};

	// The process's Metal device, the frame's command buffer, and the binding of render targets
	// (bindings nest, as Framebuffer::Bind/Unbind document).
	class MetalDevice
	{
	public:
		static MetalDevice& Get();

		id<MTLDevice> GetDevice() const { return m_Device; }
		id<MTLCommandQueue> GetQueue() const { return m_Queue; }
		id<MTLCommandBuffer> GetCommandBuffer();

		// The window being drawn to (null when there is none yet).
		void SetLayer(CAMetalLayer* layer) { m_Layer = layer; }
		CAMetalLayer* GetLayer() const { return m_Layer; }

		void BindTarget(const MetalTarget& target);
		void UnbindTarget(id<MTLTexture> color);
		const MetalTarget& GetCurrentTarget();
		// The size of the current target in pixels.
		glm::uvec2 GetTargetSize();

		void SetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height);
		// The next encoder for the current target starts by clearing it.
		void RequestClear(const glm::vec4& color);
		// The render encoder for the current target (created on first use).
		id<MTLRenderCommandEncoder> GetEncoder();
		void EndEncoder();

		// Ends the frame: shows the drawable (keeping a copy for ReadBackbuffer) and commits.
		void Present();
		// Commits the work so far and waits for the GPU (for reading results back).
		void Flush();

		Image ReadTexture(id<MTLTexture> texture, bool bgra);
		Image ReadLastFrame();
		int32_t ReadEntityID(id<MTLTexture> texture, uint32_t x, uint32_t y);
	private:
		MetalDevice();
		id<CAMetalDrawable> AcquireDrawable();
	private:
		id<MTLDevice> m_Device = nil;
		id<MTLCommandQueue> m_Queue = nil;
		id<MTLCommandBuffer> m_CommandBuffer = nil;
		id<MTLRenderCommandEncoder> m_Encoder = nil;
		CAMetalLayer* m_Layer = nil;
		id<CAMetalDrawable> m_Drawable = nil;
		id<MTLTexture> m_LastFrame = nil;

		struct Binding
		{
			MetalTarget Target;
			MTLViewport Viewport;
		};
		MetalTarget m_Target;
		std::vector<Binding> m_Stack;
		MTLViewport m_Viewport{ 0.0, 0.0, 0.0, 0.0, 0.0, 1.0 };
		bool m_ClearPending = false;
		glm::vec4 m_ClearColor{ 0.0f };
	};

}
