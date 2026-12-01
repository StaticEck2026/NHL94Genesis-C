#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Renderer/GraphicsContext.h"

struct GLFWwindow;

namespace Slapshot {

	// The presentation surface of a macOS window: a CAMetalLayer in the window's content view.
	// Either the render target of the Metal renderer (Init) or, with the software renderer, a
	// presenter that shows CPU-rendered frames (InitPresenterOnly + PresentImage).
	class MetalContext : public GraphicsContext
	{
	public:
		explicit MetalContext(GLFWwindow* window);
		~MetalContext() override;

		void Init() override;
		void InitPresenterOnly();
		void SwapBuffers() override;
		void Resize(uint32_t width, uint32_t height) override;
		Image ReadBackbuffer() override;

		void SetVSync(bool enabled);
		void PresentImage(const Image& image);
	private:
		struct Impl;
		Scope<Impl> m_Impl;
	};

}
