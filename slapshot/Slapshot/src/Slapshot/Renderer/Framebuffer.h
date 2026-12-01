#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Renderer/Image.h"
#include "Slapshot/Renderer/Texture.h"

namespace Slapshot {

	struct FramebufferSpecification
	{
		uint32_t Width = 0;
		uint32_t Height = 0;
		TextureFilter Filter = TextureFilter::Nearest;
	};

	// An off-screen render target with two attachments: an RGBA8 colour image and a 32-bit signed
	// integer image holding the entity id of the topmost drawn pixel (-1 where nothing was drawn),
	// which the editor uses for mouse picking.
	class Framebuffer
	{
	public:
		static constexpr uint32_t MaxSize = 8192;

		virtual ~Framebuffer() = default;

		// Bindings nest: Bind makes this framebuffer the render target (with a full-size
		// viewport) and Unbind restores the target and viewport that were current before.
		virtual void Bind() = 0;
		virtual void Unbind() = 0;

		// Sizes of zero or above MaxSize are rejected with a warning.
		virtual void Resize(uint32_t width, uint32_t height) = 0;
		// Returns -1 when the coordinates are outside the framebuffer. Origin is the top-left.
		virtual int ReadEntityID(int x, int y) = 0;
		virtual void ClearEntityIDs(int value) = 0;

		// Reads the colour attachment back to the CPU.
		virtual Image ReadColor() = 0;
		virtual Ref<Texture2D> GetColorAttachment() const = 0;

		virtual const FramebufferSpecification& GetSpecification() const = 0;

		static Ref<Framebuffer> Create(const FramebufferSpecification& spec);
	};

}
