#include "Slapshot/Scene/ScenePresenter.h"

#include "Slapshot/Renderer/RenderCommand.h"
#include "Slapshot/Renderer/ViewportScaler.h"

namespace Slapshot {

	void ScenePresenter::Present(Scene& scene, uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0)
			return;

		const SceneSettings& settings = scene.GetSettings();
		if (!settings.PixelPerfect)
		{
			scene.OnViewportResize(width, height);
			RenderCommand::SetViewport(0, 0, width, height);
			RenderCommand::SetClearColor(settings.ClearColor);
			RenderCommand::Clear();
			scene.RenderRuntime();
			return;
		}

		// The game at its own resolution...
		if (!m_GameFramebuffer)
		{
			FramebufferSpecification specification;
			specification.Width = settings.ReferenceWidth;
			specification.Height = settings.ReferenceHeight;
			m_GameFramebuffer = Framebuffer::Create(specification);
		}
		m_GameFramebuffer->Resize(settings.ReferenceWidth, settings.ReferenceHeight);
		scene.OnViewportResize(settings.ReferenceWidth, settings.ReferenceHeight);

		// (Rendering into the game framebuffer replaces the caller's binding; it is restored after.)
		m_GameFramebuffer->Bind();
		RenderCommand::SetClearColor(settings.ClearColor);
		RenderCommand::Clear();
		scene.RenderRuntime();
		m_GameFramebuffer->Unbind();

		// ...scaled into the target, letterboxed in black.
		RenderCommand::SetViewport(0, 0, width, height);
		RenderCommand::SetClearColor({ 0.0f, 0.0f, 0.0f, 1.0f });
		RenderCommand::Clear();
		PixelRect rect = ViewportScaler::Compute(width, height, settings.ReferenceWidth, settings.ReferenceHeight, settings.Scale, settings.PixelAspectRatio);
		RenderCommand::Blit(m_GameFramebuffer->GetColorAttachment(), rect, TextureFilter::Nearest, settings.PostProcess);
	}

}
