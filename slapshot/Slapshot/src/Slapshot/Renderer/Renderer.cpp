#include "Slapshot/Renderer/Renderer.h"

#include "Slapshot/Renderer/RenderCommand.h"
#include "Slapshot/Renderer/Renderer2D.h"

namespace Slapshot {

	void Renderer::Init()
	{
		RenderCommand::Init();
		Renderer2D::Init();
	}

	void Renderer::Shutdown()
	{
		Renderer2D::Shutdown();
		RenderCommand::Shutdown();
	}

	void Renderer::OnWindowResize(uint32_t width, uint32_t height)
	{
		RenderCommand::SetViewport(0, 0, width, height);
	}

}
