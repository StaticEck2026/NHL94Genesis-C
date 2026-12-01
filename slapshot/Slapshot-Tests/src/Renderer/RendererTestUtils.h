#pragma once

#include "Slapshot/Renderer/Framebuffer.h"
#include "Slapshot/Renderer/RenderCommand.h"
#include "Slapshot/Renderer/Renderer.h"
#include "Slapshot/Renderer/Renderer2D.h"

#include <glm/gtc/matrix_transform.hpp>

namespace Slapshot::Tests {

	// Brings the software renderer up for one test and tears it down afterwards.
	class RendererFixture
	{
	public:
		RendererFixture()
		{
			RendererAPI::SetAPI(RendererAPI::API::Software);
			Renderer::Init();
		}

		~RendererFixture()
		{
			Renderer::Shutdown();
		}

		RendererFixture(const RendererFixture&) = delete;
		RendererFixture& operator=(const RendererFixture&) = delete;
	};

	// A projection in which one world unit is one pixel, the origin is the framebuffer's
	// bottom-left corner and y points up.
	inline glm::mat4 PixelProjection(uint32_t width, uint32_t height)
	{
		return glm::ortho(0.0f, static_cast<float>(width), 0.0f, static_cast<float>(height), -1.0f, 1.0f);
	}

	inline Ref<Framebuffer> CreateBoundFramebuffer(uint32_t width, uint32_t height, const glm::vec4& clearColor = { 0.0f, 0.0f, 0.0f, 1.0f })
	{
		FramebufferSpecification specification;
		specification.Width = width;
		specification.Height = height;
		Ref<Framebuffer> framebuffer = Framebuffer::Create(specification);
		framebuffer->Bind();
		RenderCommand::SetClearColor(clearColor);
		RenderCommand::Clear();
		return framebuffer;
	}

}
