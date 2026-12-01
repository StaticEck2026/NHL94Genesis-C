#pragma once

#include "Slapshot/Renderer/GraphicsContext.h"

namespace Slapshot {

	// The software renderer's "screen": an image that draw calls target when no framebuffer is bound.
	class SoftwareContext : public GraphicsContext
	{
	public:
		SoftwareContext(uint32_t width, uint32_t height);
		~SoftwareContext() override;

		void Init() override;
		void SwapBuffers() override;
		void Resize(uint32_t width, uint32_t height) override;
		Image ReadBackbuffer() override;
	private:
		// Drawn into during the frame.
		Image m_Backbuffer;
		// The last completed frame.
		Image m_Presented;
	};

}
