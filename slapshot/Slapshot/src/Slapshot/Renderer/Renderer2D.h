#pragma once

#include "Slapshot/Renderer/Camera.h"
#include "Slapshot/Renderer/EditorCamera.h"
#include "Slapshot/Renderer/Palette.h"
#include "Slapshot/Renderer/SubTexture2D.h"
#include "Slapshot/Renderer/Texture.h"

#include <string_view>

namespace Slapshot {

	// Everything a textured quad can vary. Texture coordinates are top-left, top-right,
	// bottom-right, bottom-left with the origin at the top-left of the image.
	struct SpriteDrawParams
	{
		Ref<Texture2D> Texture;
		glm::vec2 TexCoords[4] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
		glm::vec4 Color{ 1.0f };
		float TilingFactor = 1.0f;
		// Palette row for R8 (indexed) textures; ignored for RGBA textures.
		int32_t PaletteRow = 0;
		bool FlipX = false;
		bool FlipY = false;
		int EntityID = -1;
	};

	// Batched immediate-mode 2D drawing. Primitives are drawn in submission order (painter's
	// algorithm); callers that need layering sort before submitting.
	class Renderer2D
	{
	public:
		static void Init();
		static void Shutdown();

		static void BeginScene(const Camera& camera, const glm::mat4& transform);
		static void BeginScene(const EditorCamera& camera);
		static void BeginScene(const glm::mat4& viewProjection);
		static void EndScene();
		// Draws everything submitted so far. Within one flush all quads draw first, then circles,
		// then lines, so call this between primitives of different kinds that must keep their order.
		static void Flush();

		// The palette used by indexed textures until changed. Changing it flushes the batch.
		static void SetPalette(const Ref<Palette>& palette);

		// Primitives
		static void DrawQuad(const glm::vec2& position, const glm::vec2& size, const glm::vec4& color);
		static void DrawQuad(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color);
		static void DrawQuad(const glm::vec2& position, const glm::vec2& size, const Ref<Texture2D>& texture, float tilingFactor = 1.0f, const glm::vec4& tintColor = glm::vec4(1.0f));
		static void DrawQuad(const glm::vec3& position, const glm::vec2& size, const Ref<Texture2D>& texture, float tilingFactor = 1.0f, const glm::vec4& tintColor = glm::vec4(1.0f));
		static void DrawQuad(const glm::vec3& position, const glm::vec2& size, const Ref<SubTexture2D>& subtexture, const glm::vec4& tintColor = glm::vec4(1.0f));

		static void DrawQuad(const glm::mat4& transform, const glm::vec4& color, int entityID = -1);
		static void DrawQuad(const glm::mat4& transform, const Ref<Texture2D>& texture, float tilingFactor = 1.0f, const glm::vec4& tintColor = glm::vec4(1.0f), int entityID = -1);
		static void DrawQuad(const glm::mat4& transform, const Ref<SubTexture2D>& subtexture, const glm::vec4& tintColor = glm::vec4(1.0f), int entityID = -1);

		// Rotation is in radians.
		static void DrawRotatedQuad(const glm::vec3& position, const glm::vec2& size, float rotation, const glm::vec4& color);
		static void DrawRotatedQuad(const glm::vec3& position, const glm::vec2& size, float rotation, const Ref<Texture2D>& texture, float tilingFactor = 1.0f, const glm::vec4& tintColor = glm::vec4(1.0f));

		static void DrawSprite(const glm::mat4& transform, const SpriteDrawParams& params);

		static void DrawCircle(const glm::mat4& transform, const glm::vec4& color, float thickness = 1.0f, float fade = 0.005f, int entityID = -1);

		static void DrawLine(const glm::vec3& p0, const glm::vec3& p1, const glm::vec4& color, int entityID = -1);
		static void DrawRect(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color, int entityID = -1);
		static void DrawRect(const glm::mat4& transform, const glm::vec4& color, int entityID = -1);

		// Draws text with the built-in bitmap font. One unit of the transform is one line height;
		// the text starts at the transform's origin and extends right and down. '\n' starts a new line.
		static void DrawString(std::string_view text, const glm::mat4& transform, const glm::vec4& color, int entityID = -1);
		// Size of `text` in the same units DrawString uses (width, height).
		static glm::vec2 MeasureString(std::string_view text);

		// Line width in pixels.
		static float GetLineWidth();
		static void SetLineWidth(float width);

		// Stats
		struct Statistics
		{
			uint32_t DrawCalls = 0;
			uint32_t QuadCount = 0;
			uint32_t CircleCount = 0;
			uint32_t LineCount = 0;

			uint32_t GetTotalVertexCount() const { return QuadCount * 4 + CircleCount * 4 + LineCount * 2; }
			uint32_t GetTotalIndexCount() const { return QuadCount * 6 + CircleCount * 6; }
		};
		static void ResetStats();
		static Statistics GetStats();
	private:
		static void StartBatch();
		static void NextBatch();
	};

}
