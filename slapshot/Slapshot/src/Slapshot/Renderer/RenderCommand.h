#pragma once

#include "Slapshot/Renderer/RendererAPI.h"

namespace Slapshot {

	class RenderCommand
	{
	public:
		static void Init();
		static void Shutdown();
		static bool IsInitialized() { return s_RendererAPI != nullptr; }

		static void SetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
		{
			s_RendererAPI->SetViewport(x, y, width, height);
		}

		static void SetClearColor(const glm::vec4& color)
		{
			s_RendererAPI->SetClearColor(color);
		}

		static void Clear()
		{
			s_RendererAPI->Clear();
		}

		static void DrawQuads(const QuadBatch& batch)
		{
			s_RendererAPI->DrawQuads(batch);
		}

		static void DrawCircles(const CircleBatch& batch)
		{
			s_RendererAPI->DrawCircles(batch);
		}

		static void DrawLines(const LineBatch& batch)
		{
			s_RendererAPI->DrawLines(batch);
		}

		static void DrawUI(const UIDrawCommand& command)
		{
			s_RendererAPI->DrawUI(command);
		}

		static void Blit(const Ref<Texture2D>& source, const PixelRect& rect, TextureFilter filter = TextureFilter::Nearest, const PostProcessSettings& settings = {})
		{
			s_RendererAPI->Blit(source, rect, filter, settings);
		}

		static RendererAPI& GetRendererAPI() { return *s_RendererAPI; }
	private:
		static Scope<RendererAPI> s_RendererAPI;
	};

}
