#include "Slapshot/Renderer/Renderer2D.h"

#include "Slapshot/Renderer/RenderCommand.h"

#include <glm/gtc/matrix_transform.hpp>

// stb_easy_font provides a tiny built-in bitmap font as quads, so text needs no font asset.
#if defined(__GNUC__)
	#pragma GCC diagnostic push
	#pragma GCC diagnostic ignored "-Wunused-function"
	#pragma GCC diagnostic ignored "-Wsign-compare"
	#pragma GCC diagnostic ignored "-Wunused-parameter"
	#pragma GCC diagnostic ignored "-Wpedantic"
#endif
#include <stb_easy_font.h>
#if defined(__GNUC__)
	#pragma GCC diagnostic pop
#endif

#include <array>
#include <cstring>
#include <string>
#include <vector>

namespace Slapshot {

	namespace {

		struct Renderer2DData
		{
			static constexpr uint32_t MaxQuads = 20000;
			static constexpr uint32_t MaxVertices = MaxQuads * 4;
			static constexpr uint32_t MaxTextureSlots = RendererAPI::MaxTextureSlots;

			Ref<Texture2D> WhiteTexture;

			std::vector<QuadVertex> QuadVertices;
			std::vector<CircleVertex> CircleVertices;
			std::vector<LineVertex> LineVertices;

			float LineWidth = 2.0f;

			std::array<Ref<Texture2D>, MaxTextureSlots> TextureSlots;
			uint32_t TextureSlotIndex = 1; // 0 = white texture

			Ref<Palette> CurrentPalette;

			// Top-left, top-right, bottom-right, bottom-left of a unit quad centred on the origin.
			glm::vec4 QuadVertexPositions[4];

			glm::mat4 ViewProjection{ 1.0f };
			bool SceneActive = false;

			Renderer2D::Statistics Stats;
		};

		Scope<Renderer2DData> s_Data;

		// stb_easy_font glyphs are 12 units tall including line spacing.
		constexpr float c_FontLineHeight = 12.0f;

	}

	void Renderer2D::Init()
	{
		s_Data = CreateScope<Renderer2DData>();
		s_Data->QuadVertices.reserve(Renderer2DData::MaxVertices);
		s_Data->CircleVertices.reserve(Renderer2DData::MaxVertices);
		s_Data->LineVertices.reserve(Renderer2DData::MaxVertices);

		TextureSpecification whiteSpecification;
		s_Data->WhiteTexture = Texture2D::Create(whiteSpecification);
		const uint8_t whiteTextureData[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
		s_Data->WhiteTexture->SetData(whiteTextureData);

		s_Data->TextureSlots[0] = s_Data->WhiteTexture;

		s_Data->QuadVertexPositions[0] = { -0.5f,  0.5f, 0.0f, 1.0f };
		s_Data->QuadVertexPositions[1] = {  0.5f,  0.5f, 0.0f, 1.0f };
		s_Data->QuadVertexPositions[2] = {  0.5f, -0.5f, 0.0f, 1.0f };
		s_Data->QuadVertexPositions[3] = { -0.5f, -0.5f, 0.0f, 1.0f };
	}

	void Renderer2D::Shutdown()
	{
		s_Data.reset();
	}

	void Renderer2D::BeginScene(const Camera& camera, const glm::mat4& transform)
	{
		BeginScene(camera.GetProjection() * glm::inverse(transform));
	}

	void Renderer2D::BeginScene(const EditorCamera& camera)
	{
		BeginScene(camera.GetViewProjection());
	}

	void Renderer2D::BeginScene(const glm::mat4& viewProjection)
	{
		SS_CORE_ASSERT(s_Data, "Renderer2D::Init has not been called");
		SS_CORE_ASSERT(!s_Data->SceneActive, "Renderer2D::BeginScene called twice without EndScene");
		s_Data->ViewProjection = viewProjection;
		s_Data->SceneActive = true;
		StartBatch();
	}

	void Renderer2D::EndScene()
	{
		Flush();
		s_Data->SceneActive = false;
		// Do not keep textures alive between scenes.
		for (uint32_t i = 1; i < s_Data->TextureSlotIndex; i++)
			s_Data->TextureSlots[i].reset();
		s_Data->TextureSlotIndex = 1;
		s_Data->CurrentPalette.reset();
	}

	void Renderer2D::StartBatch()
	{
		s_Data->QuadVertices.clear();
		s_Data->CircleVertices.clear();
		s_Data->LineVertices.clear();
		s_Data->TextureSlotIndex = 1;
	}

	void Renderer2D::Flush()
	{
		// Quads, then circles, then lines: within one batch every primitive type keeps its own
		// submission order. Callers that interleave types across layers flush between layers.
		if (!s_Data->QuadVertices.empty())
		{
			QuadBatch batch;
			batch.Vertices = s_Data->QuadVertices;
			batch.Textures = std::span<const Ref<Texture2D>>(s_Data->TextureSlots.data(), s_Data->TextureSlotIndex);
			batch.Palette = s_Data->CurrentPalette ? s_Data->CurrentPalette->GetTexture() : nullptr;
			batch.ViewProjection = s_Data->ViewProjection;
			RenderCommand::DrawQuads(batch);
			s_Data->Stats.DrawCalls++;
		}

		if (!s_Data->CircleVertices.empty())
		{
			CircleBatch batch;
			batch.Vertices = s_Data->CircleVertices;
			batch.ViewProjection = s_Data->ViewProjection;
			RenderCommand::DrawCircles(batch);
			s_Data->Stats.DrawCalls++;
		}

		if (!s_Data->LineVertices.empty())
		{
			LineBatch batch;
			batch.Vertices = s_Data->LineVertices;
			batch.Width = s_Data->LineWidth;
			batch.ViewProjection = s_Data->ViewProjection;
			RenderCommand::DrawLines(batch);
			s_Data->Stats.DrawCalls++;
		}

		StartBatch();
	}

	void Renderer2D::NextBatch()
	{
		Flush();
	}

	void Renderer2D::SetPalette(const Ref<Palette>& palette)
	{
		if (s_Data->CurrentPalette == palette)
			return;
		NextBatch();
		s_Data->CurrentPalette = palette;
	}

	void Renderer2D::DrawQuad(const glm::vec2& position, const glm::vec2& size, const glm::vec4& color)
	{
		DrawQuad({ position.x, position.y, 0.0f }, size, color);
	}

	void Renderer2D::DrawQuad(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color)
	{
		glm::mat4 transform = glm::translate(glm::mat4(1.0f), position)
			* glm::scale(glm::mat4(1.0f), { size.x, size.y, 1.0f });

		DrawQuad(transform, color);
	}

	void Renderer2D::DrawQuad(const glm::vec2& position, const glm::vec2& size, const Ref<Texture2D>& texture, float tilingFactor, const glm::vec4& tintColor)
	{
		DrawQuad({ position.x, position.y, 0.0f }, size, texture, tilingFactor, tintColor);
	}

	void Renderer2D::DrawQuad(const glm::vec3& position, const glm::vec2& size, const Ref<Texture2D>& texture, float tilingFactor, const glm::vec4& tintColor)
	{
		glm::mat4 transform = glm::translate(glm::mat4(1.0f), position)
			* glm::scale(glm::mat4(1.0f), { size.x, size.y, 1.0f });

		DrawQuad(transform, texture, tilingFactor, tintColor);
	}

	void Renderer2D::DrawQuad(const glm::vec3& position, const glm::vec2& size, const Ref<SubTexture2D>& subtexture, const glm::vec4& tintColor)
	{
		glm::mat4 transform = glm::translate(glm::mat4(1.0f), position)
			* glm::scale(glm::mat4(1.0f), { size.x, size.y, 1.0f });

		DrawQuad(transform, subtexture, tintColor);
	}

	void Renderer2D::DrawQuad(const glm::mat4& transform, const glm::vec4& color, int entityID)
	{
		SpriteDrawParams params;
		params.Color = color;
		params.EntityID = entityID;
		DrawSprite(transform, params);
	}

	void Renderer2D::DrawQuad(const glm::mat4& transform, const Ref<Texture2D>& texture, float tilingFactor, const glm::vec4& tintColor, int entityID)
	{
		SpriteDrawParams params;
		params.Texture = texture;
		params.Color = tintColor;
		params.TilingFactor = tilingFactor;
		params.EntityID = entityID;
		DrawSprite(transform, params);
	}

	void Renderer2D::DrawQuad(const glm::mat4& transform, const Ref<SubTexture2D>& subtexture, const glm::vec4& tintColor, int entityID)
	{
		SS_CORE_ASSERT(subtexture, "DrawQuad needs a subtexture");
		SpriteDrawParams params;
		params.Texture = subtexture->GetTexture();
		std::memcpy(params.TexCoords, subtexture->GetTexCoords(), sizeof(params.TexCoords));
		params.Color = tintColor;
		params.EntityID = entityID;
		DrawSprite(transform, params);
	}

	void Renderer2D::DrawRotatedQuad(const glm::vec3& position, const glm::vec2& size, float rotation, const glm::vec4& color)
	{
		glm::mat4 transform = glm::translate(glm::mat4(1.0f), position)
			* glm::rotate(glm::mat4(1.0f), rotation, { 0.0f, 0.0f, 1.0f })
			* glm::scale(glm::mat4(1.0f), { size.x, size.y, 1.0f });

		DrawQuad(transform, color);
	}

	void Renderer2D::DrawRotatedQuad(const glm::vec3& position, const glm::vec2& size, float rotation, const Ref<Texture2D>& texture, float tilingFactor, const glm::vec4& tintColor)
	{
		glm::mat4 transform = glm::translate(glm::mat4(1.0f), position)
			* glm::rotate(glm::mat4(1.0f), rotation, { 0.0f, 0.0f, 1.0f })
			* glm::scale(glm::mat4(1.0f), { size.x, size.y, 1.0f });

		DrawQuad(transform, texture, tilingFactor, tintColor);
	}

	void Renderer2D::DrawSprite(const glm::mat4& transform, const SpriteDrawParams& params)
	{
		SS_CORE_ASSERT(s_Data && s_Data->SceneActive, "Renderer2D draw call outside BeginScene/EndScene");

		if (s_Data->QuadVertices.size() + 4 > Renderer2DData::MaxVertices)
			NextBatch();

		float textureIndex = 0.0f;
		if (params.Texture)
		{
			for (uint32_t i = 1; i < s_Data->TextureSlotIndex; i++)
			{
				if (*s_Data->TextureSlots[i] == *params.Texture)
				{
					textureIndex = static_cast<float>(i);
					break;
				}
			}

			if (textureIndex == 0.0f)
			{
				if (s_Data->TextureSlotIndex >= Renderer2DData::MaxTextureSlots)
					NextBatch();

				textureIndex = static_cast<float>(s_Data->TextureSlotIndex);
				s_Data->TextureSlots[s_Data->TextureSlotIndex] = params.Texture;
				s_Data->TextureSlotIndex++;
			}
		}

		bool indexed = params.Texture && params.Texture->GetSpecification().Format == ImageFormat::R8;

		glm::vec2 texCoords[4];
		for (size_t i = 0; i < 4; i++)
			texCoords[i] = params.TexCoords[i];
		if (params.FlipX)
		{
			std::swap(texCoords[0], texCoords[1]);
			std::swap(texCoords[3], texCoords[2]);
		}
		if (params.FlipY)
		{
			std::swap(texCoords[0], texCoords[3]);
			std::swap(texCoords[1], texCoords[2]);
		}

		for (size_t i = 0; i < 4; i++)
		{
			QuadVertex vertex;
			vertex.Position = transform * s_Data->QuadVertexPositions[i];
			vertex.Color = params.Color;
			vertex.TexCoord = texCoords[i] * params.TilingFactor;
			vertex.TexIndex = textureIndex;
			vertex.PaletteRow = indexed ? static_cast<float>(params.PaletteRow) : -1.0f;
			vertex.EntityID = params.EntityID;
			s_Data->QuadVertices.push_back(vertex);
		}

		s_Data->Stats.QuadCount++;
	}

	void Renderer2D::DrawCircle(const glm::mat4& transform, const glm::vec4& color, float thickness, float fade, int entityID)
	{
		SS_CORE_ASSERT(s_Data && s_Data->SceneActive, "Renderer2D draw call outside BeginScene/EndScene");

		if (s_Data->CircleVertices.size() + 4 > Renderer2DData::MaxVertices)
			NextBatch();

		for (size_t i = 0; i < 4; i++)
		{
			CircleVertex vertex;
			vertex.WorldPosition = transform * s_Data->QuadVertexPositions[i];
			vertex.LocalPosition = s_Data->QuadVertexPositions[i] * 2.0f;
			vertex.Color = color;
			vertex.Thickness = thickness;
			vertex.Fade = fade;
			vertex.EntityID = entityID;
			s_Data->CircleVertices.push_back(vertex);
		}

		s_Data->Stats.CircleCount++;
	}

	void Renderer2D::DrawLine(const glm::vec3& p0, const glm::vec3& p1, const glm::vec4& color, int entityID)
	{
		SS_CORE_ASSERT(s_Data && s_Data->SceneActive, "Renderer2D draw call outside BeginScene/EndScene");

		if (s_Data->LineVertices.size() + 2 > Renderer2DData::MaxVertices)
			NextBatch();

		s_Data->LineVertices.push_back({ p0, color, entityID });
		s_Data->LineVertices.push_back({ p1, color, entityID });

		s_Data->Stats.LineCount++;
	}

	void Renderer2D::DrawRect(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color, int entityID)
	{
		glm::vec3 p0 = glm::vec3(position.x - size.x * 0.5f, position.y - size.y * 0.5f, position.z);
		glm::vec3 p1 = glm::vec3(position.x + size.x * 0.5f, position.y - size.y * 0.5f, position.z);
		glm::vec3 p2 = glm::vec3(position.x + size.x * 0.5f, position.y + size.y * 0.5f, position.z);
		glm::vec3 p3 = glm::vec3(position.x - size.x * 0.5f, position.y + size.y * 0.5f, position.z);

		DrawLine(p0, p1, color, entityID);
		DrawLine(p1, p2, color, entityID);
		DrawLine(p2, p3, color, entityID);
		DrawLine(p3, p0, color, entityID);
	}

	void Renderer2D::DrawRect(const glm::mat4& transform, const glm::vec4& color, int entityID)
	{
		glm::vec3 lineVertices[4];
		for (size_t i = 0; i < 4; i++)
			lineVertices[i] = transform * s_Data->QuadVertexPositions[i];

		DrawLine(lineVertices[0], lineVertices[1], color, entityID);
		DrawLine(lineVertices[1], lineVertices[2], color, entityID);
		DrawLine(lineVertices[2], lineVertices[3], color, entityID);
		DrawLine(lineVertices[3], lineVertices[0], color, entityID);
	}

	void Renderer2D::DrawString(std::string_view text, const glm::mat4& transform, const glm::vec4& color, int entityID)
	{
		SS_CORE_ASSERT(s_Data && s_Data->SceneActive, "Renderer2D draw call outside BeginScene/EndScene");
		if (text.empty())
			return;

		// stb_easy_font emits at most ~270 bytes per character (16 bytes per vertex, 4 per quad).
		std::string terminated(text);
		std::vector<char> buffer(terminated.size() * 272 + 64);
		int quadCount = stb_easy_font_print(0.0f, 0.0f, terminated.data(), nullptr, buffer.data(), static_cast<int>(buffer.size()));

		struct EasyFontVertex
		{
			float X, Y, Z;
			uint8_t Color[4];
		};

		const float scale = 1.0f / c_FontLineHeight;
		for (int quad = 0; quad < quadCount; quad++)
		{
			if (s_Data->QuadVertices.size() + 4 > Renderer2DData::MaxVertices)
				NextBatch();

			for (int corner = 0; corner < 4; corner++)
			{
				EasyFontVertex source;
				std::memcpy(&source, buffer.data() + static_cast<size_t>(quad * 4 + corner) * sizeof(EasyFontVertex), sizeof(EasyFontVertex));

				QuadVertex vertex;
				// The font's y axis points down; world y points up.
				vertex.Position = transform * glm::vec4(source.X * scale, -source.Y * scale, 0.0f, 1.0f);
				vertex.Color = color;
				vertex.TexCoord = { 0.0f, 0.0f };
				vertex.TexIndex = 0.0f;
				vertex.PaletteRow = -1.0f;
				vertex.EntityID = entityID;
				s_Data->QuadVertices.push_back(vertex);
			}
			s_Data->Stats.QuadCount++;
		}
	}

	glm::vec2 Renderer2D::MeasureString(std::string_view text)
	{
		if (text.empty())
			return { 0.0f, 0.0f };
		std::string terminated(text);
		float width = static_cast<float>(stb_easy_font_width(terminated.data()));
		float height = static_cast<float>(stb_easy_font_height(terminated.data()));
		return { width / c_FontLineHeight, height / c_FontLineHeight };
	}

	float Renderer2D::GetLineWidth()
	{
		return s_Data->LineWidth;
	}

	void Renderer2D::SetLineWidth(float width)
	{
		if (width == s_Data->LineWidth)
			return;
		// Lines already submitted keep the width they were submitted with.
		if (s_Data->SceneActive)
			NextBatch();
		s_Data->LineWidth = width;
	}

	void Renderer2D::ResetStats()
	{
		s_Data->Stats = Statistics{};
	}

	Renderer2D::Statistics Renderer2D::GetStats()
	{
		return s_Data->Stats;
	}

}
