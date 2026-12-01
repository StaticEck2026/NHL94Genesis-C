#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Renderer/Framebuffer.h"
#include "Slapshot/Renderer/PostProcess.h"
#include "Slapshot/Renderer/Texture.h"

#include <glm/glm.hpp>

#include <span>

namespace Slapshot {

	struct QuadVertex
	{
		glm::vec3 Position;
		glm::vec4 Color;
		glm::vec2 TexCoord;
		// Index into the batch's texture list.
		float TexIndex;
		// Row of the batch's palette to look colours up in, or -1 for a direct RGBA texture.
		float PaletteRow;
		// Editor-only
		int EntityID;
	};

	struct CircleVertex
	{
		glm::vec3 WorldPosition;
		// Position within the quad in [-1, 1].
		glm::vec3 LocalPosition;
		glm::vec4 Color;
		float Thickness;
		float Fade;
		// Editor-only
		int EntityID;
	};

	struct LineVertex
	{
		glm::vec3 Position;
		glm::vec4 Color;
		// Editor-only
		int EntityID;
	};

	struct QuadBatch
	{
		// Four vertices per quad: top-left, top-right, bottom-right, bottom-left of the texture.
		std::span<const QuadVertex> Vertices;
		std::span<const Ref<Texture2D>> Textures;
		// RGBA8 texture, 16 colours wide, one row per palette line. May be null when no vertex uses a palette.
		Ref<Texture2D> Palette;
		glm::mat4 ViewProjection{ 1.0f };
	};

	struct CircleBatch
	{
		std::span<const CircleVertex> Vertices;
		glm::mat4 ViewProjection{ 1.0f };
	};

	struct LineBatch
	{
		// Two vertices per line segment.
		std::span<const LineVertex> Vertices;
		float Width = 1.0f;
		glm::mat4 ViewProjection{ 1.0f };
	};

	// A vertex of user-interface geometry (Dear ImGui's layout): pixels, origin top-left.
	struct UIVertex
	{
		glm::vec2 Position;
		glm::vec2 TexCoord;
		// 0xAABBGGRR
		uint32_t Color;
	};

	struct UIDrawCommand
	{
		std::span<const UIVertex> Vertices;
		std::span<const uint32_t> Indices;
		// RGBA8; null draws untextured.
		Ref<Texture2D> Texture;
		// Pixels: x, y of the top-left corner, then the bottom-right corner (exclusive).
		glm::vec4 ClipRect{ 0.0f };
	};

	// The drawing back end. Draw calls go to the bound framebuffer, or to the window's back buffer
	// when none is bound.
	class RendererAPI
	{
	public:
		enum class API
		{
			None = 0, Software = 1, Metal = 2
		};

		// Maximum textures a single quad batch may reference.
		static constexpr uint32_t MaxTextureSlots = 16;
	public:
		virtual ~RendererAPI() = default;

		virtual void Init() = 0;
		virtual void SetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height) = 0;
		virtual void SetClearColor(const glm::vec4& color) = 0;
		virtual void Clear() = 0;

		virtual void DrawQuads(const QuadBatch& batch) = 0;
		virtual void DrawCircles(const CircleBatch& batch) = 0;
		virtual void DrawLines(const LineBatch& batch) = 0;
		// Indexed triangles in target pixels with straight-alpha blending, clipped to the rect.
		virtual void DrawUI(const UIDrawCommand& command) = 0;

		// Draws `source` scaled into `rect` (pixels, origin top-left) of the current target,
		// with optional post-processing. Used to present the game image to the screen.
		virtual void Blit(const Ref<Texture2D>& source, const PixelRect& rect, TextureFilter filter, const PostProcessSettings& settings) = 0;

		static API GetAPI() { return s_API; }
		// Must be called before the renderer is initialized.
		static void SetAPI(API api) { s_API = api; }
		static Scope<RendererAPI> Create();
	private:
		static API s_API;
	};

}
