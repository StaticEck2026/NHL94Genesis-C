#pragma once

#include "Slapshot/Renderer/Framebuffer.h"
#include "Slapshot/Scene/Scene.h"

namespace Slapshot {

	// Draws a running scene into the bound render target the way the player sees it: through
	// the primary camera, and for pixel-perfect scenes at the reference resolution, scaled to
	// the target with the scene's scale mode and post-processing. The editor's play view and the
	// runtime use this same code.
	class ScenePresenter
	{
	public:
		// `width` x `height` is the size of the bound target in pixels.
		void Present(Scene& scene, uint32_t width, uint32_t height);
	private:
		Ref<Framebuffer> m_GameFramebuffer;
	};

}
