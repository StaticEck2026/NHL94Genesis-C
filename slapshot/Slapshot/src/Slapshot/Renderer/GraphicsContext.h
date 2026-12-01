#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Renderer/Image.h"

namespace Slapshot {

	// The presentation surface of one window.
	class GraphicsContext
	{
	public:
		virtual ~GraphicsContext() = default;

		virtual void Init() = 0;
		virtual void SwapBuffers() = 0;
		virtual void Resize(uint32_t width, uint32_t height) = 0;
		// The most recently presented frame; what a screenshot of the window would show.
		virtual Image ReadBackbuffer() = 0;
	};

}
