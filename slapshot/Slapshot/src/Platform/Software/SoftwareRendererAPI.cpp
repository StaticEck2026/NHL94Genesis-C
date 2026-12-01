#include "Platform/Software/SoftwareRendererAPI.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Slapshot {

	namespace {

		struct Viewport
		{
			int32_t X = 0, Y = 0;
			int32_t Width = 0, Height = 0;
		};

		struct Binding
		{
			SoftwareRenderTarget Target;
			Viewport SavedViewport;
		};

		struct SoftwareState
		{
			Image* Backbuffer = nullptr;
			SoftwareRenderTarget Bound;
			// Framebuffers bound before the current one, with the viewport each replaced.
			std::vector<Binding> BindStack;
			int32_t ViewportX = 0, ViewportY = 0;
			int32_t ViewportWidth = 0, ViewportHeight = 0;
		};

		SoftwareState s_State;

		SoftwareRenderTarget GetCurrentTarget()
		{
			if (s_State.Bound.Color)
				return s_State.Bound;
			return { s_State.Backbuffer, nullptr };
		}

		struct ClipRect
		{
			int32_t MinX, MinY, MaxX, MaxY; // Max is exclusive

			bool IsEmpty() const { return MinX >= MaxX || MinY >= MaxY; }
		};

		ClipRect GetClipRect(const SoftwareRenderTarget& target)
		{
			ClipRect clip;
			clip.MinX = std::max(0, s_State.ViewportX);
			clip.MinY = std::max(0, s_State.ViewportY);
			clip.MaxX = std::min(static_cast<int32_t>(target.Color->Width), s_State.ViewportX + s_State.ViewportWidth);
			clip.MaxY = std::min(static_cast<int32_t>(target.Color->Height), s_State.ViewportY + s_State.ViewportHeight);
			return clip;
		}

		// World position -> pixel coordinates in the target (origin top-left, y down).
		glm::vec2 ToScreen(const glm::mat4& viewProjection, const glm::vec3& position)
		{
			glm::vec4 clip = viewProjection * glm::vec4(position, 1.0f);
			if (clip.w != 0.0f)
			{
				clip.x /= clip.w;
				clip.y /= clip.w;
			}
			return {
				(clip.x * 0.5f + 0.5f) * static_cast<float>(s_State.ViewportWidth) + static_cast<float>(s_State.ViewportX),
				(1.0f - (clip.y * 0.5f + 0.5f)) * static_cast<float>(s_State.ViewportHeight) + static_cast<float>(s_State.ViewportY)
			};
		}

		uint8_t ToByte(float value)
		{
			return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
		}

		void WriteFragment(const SoftwareRenderTarget& target, int32_t x, int32_t y, const glm::vec4& color, int entityID)
		{
			if (!(color.a > 0.0f))
				return;

			size_t index = static_cast<size_t>(y) * target.Color->Width + static_cast<size_t>(x);
			uint8_t* destination = &target.Color->Pixels[index * 4];
			float alpha = std::min(color.a, 1.0f);
			if (alpha >= 1.0f)
			{
				destination[0] = ToByte(color.r);
				destination[1] = ToByte(color.g);
				destination[2] = ToByte(color.b);
				destination[3] = 255;
			}
			else
			{
				constexpr float scale = 1.0f / 255.0f;
				float inverse = 1.0f - alpha;
				destination[0] = ToByte(color.r * alpha + static_cast<float>(destination[0]) * scale * inverse);
				destination[1] = ToByte(color.g * alpha + static_cast<float>(destination[1]) * scale * inverse);
				destination[2] = ToByte(color.b * alpha + static_cast<float>(destination[2]) * scale * inverse);
				destination[3] = ToByte(alpha + static_cast<float>(destination[3]) * scale * inverse);
			}

			if (target.EntityIDs)
				(*target.EntityIDs)[index] = entityID;
		}

		constexpr int32_t c_SubpixelBits = 4;
		constexpr int64_t c_SubpixelScale = 1 << c_SubpixelBits;
		// Triangles further out than this are rejected: they cannot be drawn exactly in 28.4 fixed
		// point, and nothing a 2D scene legitimately draws is that far off screen.
		constexpr float c_MaxCoordinate = 1.0e6f;

		struct FixedPoint
		{
			int64_t X, Y;
		};

		int64_t EdgeFunction(const FixedPoint& a, const FixedPoint& b, const FixedPoint& p)
		{
			return (b.X - a.X) * (p.Y - a.Y) - (b.Y - a.Y) * (p.X - a.X);
		}

		bool IsTopLeftEdge(const FixedPoint& a, const FixedPoint& b)
		{
			int64_t dx = b.X - a.X;
			int64_t dy = b.Y - a.Y;
			return (dy == 0 && dx > 0) || dy < 0;
		}

		// Calls fragment(x, y, w0, w1, w2) for every covered pixel; the weights are the barycentric
		// coordinates of the pixel centre with respect to p0, p1, p2.
		template<typename Fragment>
		void RasterizeTriangle(const ClipRect& clip, glm::vec2 p0, glm::vec2 p1, glm::vec2 p2, Fragment&& fragment)
		{
			for (const glm::vec2& p : { p0, p1, p2 })
			{
				if (!std::isfinite(p.x) || !std::isfinite(p.y) || std::abs(p.x) > c_MaxCoordinate || std::abs(p.y) > c_MaxCoordinate)
					return;
			}

			auto toFixed = [](glm::vec2 p)
			{
				return FixedPoint{ std::llround(static_cast<double>(p.x) * c_SubpixelScale), std::llround(static_cast<double>(p.y) * c_SubpixelScale) };
			};
			FixedPoint v0 = toFixed(p0), v1 = toFixed(p1), v2 = toFixed(p2);

			int64_t area = EdgeFunction(v0, v1, v2);
			if (area == 0)
				return;
			// Make the winding clockwise on screen so interior edge functions are positive.
			bool swapped = area < 0;
			if (swapped)
			{
				std::swap(v1, v2);
				area = -area;
			}

			int32_t minX = static_cast<int32_t>(std::min({ v0.X, v1.X, v2.X }) >> c_SubpixelBits);
			int32_t minY = static_cast<int32_t>(std::min({ v0.Y, v1.Y, v2.Y }) >> c_SubpixelBits);
			int32_t maxX = static_cast<int32_t>((std::max({ v0.X, v1.X, v2.X }) + c_SubpixelScale - 1) >> c_SubpixelBits);
			int32_t maxY = static_cast<int32_t>((std::max({ v0.Y, v1.Y, v2.Y }) + c_SubpixelScale - 1) >> c_SubpixelBits);
			minX = std::max(minX, clip.MinX);
			minY = std::max(minY, clip.MinY);
			maxX = std::min(maxX, clip.MaxX);
			maxY = std::min(maxY, clip.MaxY);
			if (minX >= maxX || minY >= maxY)
				return;

			int64_t bias0 = IsTopLeftEdge(v1, v2) ? 0 : -1;
			int64_t bias1 = IsTopLeftEdge(v2, v0) ? 0 : -1;
			int64_t bias2 = IsTopLeftEdge(v0, v1) ? 0 : -1;
			float inverseArea = 1.0f / static_cast<float>(area);

			for (int32_t y = minY; y < maxY; y++)
			{
				for (int32_t x = minX; x < maxX; x++)
				{
					FixedPoint p{ static_cast<int64_t>(x) * c_SubpixelScale + c_SubpixelScale / 2, static_cast<int64_t>(y) * c_SubpixelScale + c_SubpixelScale / 2 };
					int64_t e0 = EdgeFunction(v1, v2, p);
					int64_t e1 = EdgeFunction(v2, v0, p);
					int64_t e2 = EdgeFunction(v0, v1, p);
					if (e0 + bias0 < 0 || e1 + bias1 < 0 || e2 + bias2 < 0)
						continue;

					float w0 = static_cast<float>(e0) * inverseArea;
					float w1 = static_cast<float>(e1) * inverseArea;
					float w2 = static_cast<float>(e2) * inverseArea;
					if (swapped)
						fragment(x, y, w0, w2, w1);
					else
						fragment(x, y, w0, w1, w2);
				}
			}
		}

		template<typename Fragment>
		void RasterizeQuad(const ClipRect& clip, const glm::vec2 screen[4], Fragment&& fragment)
		{
			// fragment(x, y, weights[4]) with weights matching the quad's four vertices.
			RasterizeTriangle(clip, screen[0], screen[1], screen[2], [&](int32_t x, int32_t y, float w0, float w1, float w2)
			{
				const float weights[4] = { w0, w1, w2, 0.0f };
				fragment(x, y, weights);
			});
			RasterizeTriangle(clip, screen[0], screen[2], screen[3], [&](int32_t x, int32_t y, float w0, float w1, float w2)
			{
				const float weights[4] = { w0, 0.0f, w1, w2 };
				fragment(x, y, weights);
			});
		}

		template<typename T>
		T Interpolate(const float weights[4], const T& a, const T& b, const T& c, const T& d)
		{
			return a * weights[0] + b * weights[1] + c * weights[2] + d * weights[3];
		}

	}

	void SoftwareRendererAPI::SetBackbuffer(Image* backbuffer)
	{
		s_State.Backbuffer = backbuffer;
	}

	void SoftwareRendererAPI::BindTarget(const SoftwareRenderTarget& target)
	{
		Viewport viewport{ s_State.ViewportX, s_State.ViewportY, s_State.ViewportWidth, s_State.ViewportHeight };
		s_State.BindStack.push_back({ s_State.Bound, viewport });
		s_State.Bound = target;
	}

	void SoftwareRendererAPI::UnbindTargetIfBound(const Image* color)
	{
		if (s_State.Bound.Color == color && color != nullptr)
		{
			// Back to whatever was bound before, with its viewport.
			Binding previous = s_State.BindStack.empty() ? Binding{} : s_State.BindStack.back();
			if (!s_State.BindStack.empty())
				s_State.BindStack.pop_back();
			s_State.Bound = previous.Target;
			if (previous.SavedViewport.Width > 0)
				SetCurrentViewport(static_cast<uint32_t>(previous.SavedViewport.X), static_cast<uint32_t>(previous.SavedViewport.Y),
					static_cast<uint32_t>(previous.SavedViewport.Width), static_cast<uint32_t>(previous.SavedViewport.Height));
			else if (!s_State.Bound.Color && s_State.Backbuffer)
				SetCurrentViewport(0, 0, s_State.Backbuffer->Width, s_State.Backbuffer->Height);
		}

		// A framebuffer that goes away while it is lower in the stack must not be restored later.
		for (Binding& binding : s_State.BindStack)
		{
			if (binding.Target.Color == color && color != nullptr)
				binding.Target = {};
		}
	}

	void SoftwareRendererAPI::SetCurrentViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
	{
		s_State.ViewportX = static_cast<int32_t>(x);
		s_State.ViewportY = static_cast<int32_t>(y);
		s_State.ViewportWidth = static_cast<int32_t>(width);
		s_State.ViewportHeight = static_cast<int32_t>(height);
	}

	void SoftwareRendererAPI::Init()
	{
	}

	void SoftwareRendererAPI::SetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
	{
		SetCurrentViewport(x, y, width, height);
	}

	void SoftwareRendererAPI::SetClearColor(const glm::vec4& color)
	{
		m_ClearColor = color;
	}

	void SoftwareRendererAPI::Clear()
	{
		SoftwareRenderTarget target = GetCurrentTarget();
		if (!target.Color)
			return;

		target.Color->Fill(PackRGBA(ToByte(m_ClearColor.r), ToByte(m_ClearColor.g), ToByte(m_ClearColor.b), ToByte(m_ClearColor.a)));
		if (target.EntityIDs)
			std::fill(target.EntityIDs->begin(), target.EntityIDs->end(), -1);
	}

	void SoftwareRendererAPI::DrawQuads(const QuadBatch& batch)
	{
		SoftwareRenderTarget target = GetCurrentTarget();
		if (!target.Color)
			return;
		ClipRect clip = GetClipRect(target);
		if (clip.IsEmpty())
			return;

		const SoftwareTexture2D* palette = static_cast<const SoftwareTexture2D*>(batch.Palette.get());

		for (size_t first = 0; first + 4 <= batch.Vertices.size(); first += 4)
		{
			const QuadVertex* v = &batch.Vertices[first];

			glm::vec2 screen[4];
			for (int i = 0; i < 4; i++)
				screen[i] = ToScreen(batch.ViewProjection, v[i].Position);

			const SoftwareTexture2D* texture = nullptr;
			int32_t textureIndex = static_cast<int32_t>(v[0].TexIndex);
			if (textureIndex >= 0 && static_cast<size_t>(textureIndex) < batch.Textures.size())
				texture = static_cast<const SoftwareTexture2D*>(batch.Textures[static_cast<size_t>(textureIndex)].get());

			bool indexed = texture && texture->GetSpecification().Format == ImageFormat::R8;
			int32_t paletteRow = static_cast<int32_t>(v[0].PaletteRow);
			bool flatColor = v[0].Color == v[1].Color && v[0].Color == v[2].Color && v[0].Color == v[3].Color;
			int entityID = v[0].EntityID;

			RasterizeQuad(clip, screen, [&](int32_t x, int32_t y, const float weights[4])
			{
				glm::vec4 color = flatColor ? v[0].Color : Interpolate(weights, v[0].Color, v[1].Color, v[2].Color, v[3].Color);
				if (texture)
				{
					glm::vec2 uv = Interpolate(weights, v[0].TexCoord, v[1].TexCoord, v[2].TexCoord, v[3].TexCoord);
					if (indexed)
					{
						// Indexed art without a palette cannot be coloured: draw nothing rather than garbage.
						if (!palette || paletteRow < 0)
							return;
						uint8_t index = texture->SampleIndex(uv.x, uv.y);
						uint32_t texel = palette->Fetch(index, paletteRow);
						color *= glm::vec4(
							static_cast<float>(texel & 0xFF), static_cast<float>((texel >> 8) & 0xFF),
							static_cast<float>((texel >> 16) & 0xFF), static_cast<float>((texel >> 24) & 0xFF)) * (1.0f / 255.0f);
					}
					else
					{
						color *= texture->Sample(uv.x, uv.y);
					}
				}
				WriteFragment(target, x, y, color, entityID);
			});
		}
	}

	void SoftwareRendererAPI::DrawCircles(const CircleBatch& batch)
	{
		SoftwareRenderTarget target = GetCurrentTarget();
		if (!target.Color)
			return;
		ClipRect clip = GetClipRect(target);
		if (clip.IsEmpty())
			return;

		for (size_t first = 0; first + 4 <= batch.Vertices.size(); first += 4)
		{
			const CircleVertex* v = &batch.Vertices[first];

			glm::vec2 screen[4];
			for (int i = 0; i < 4; i++)
				screen[i] = ToScreen(batch.ViewProjection, v[i].WorldPosition);

			RasterizeQuad(clip, screen, [&](int32_t x, int32_t y, const float weights[4])
			{
				glm::vec3 local = Interpolate(weights, v[0].LocalPosition, v[1].LocalPosition, v[2].LocalPosition, v[3].LocalPosition);
				float fade = std::max(v[0].Fade, 1.0e-5f);
				float distance = 1.0f - glm::length(glm::vec2(local));
				float circle = glm::smoothstep(0.0f, fade, distance);
				circle *= glm::smoothstep(v[0].Thickness + fade, v[0].Thickness, distance);

				glm::vec4 color = v[0].Color;
				color.a *= circle;
				WriteFragment(target, x, y, color, v[0].EntityID);
			});
		}
	}

	void SoftwareRendererAPI::DrawLines(const LineBatch& batch)
	{
		SoftwareRenderTarget target = GetCurrentTarget();
		if (!target.Color)
			return;
		ClipRect clip = GetClipRect(target);
		if (clip.IsEmpty())
			return;

		float halfWidth = std::max(batch.Width, 1.0f) * 0.5f;

		for (size_t first = 0; first + 2 <= batch.Vertices.size(); first += 2)
		{
			const LineVertex& start = batch.Vertices[first];
			const LineVertex& end = batch.Vertices[first + 1];

			glm::vec2 a = ToScreen(batch.ViewProjection, start.Position);
			glm::vec2 b = ToScreen(batch.ViewProjection, end.Position);
			glm::vec2 direction = b - a;
			float length = glm::length(direction);
			// A zero-length line still marks its pixel.
			direction = length > 1.0e-6f ? direction / length : glm::vec2(1.0f, 0.0f);
			glm::vec2 normal = glm::vec2(-direction.y, direction.x) * halfWidth;
			// Extend by half the width so line caps are square and consecutive segments join.
			glm::vec2 cap = direction * halfWidth;

			const glm::vec2 screen[4] = { a - cap + normal, b + cap + normal, b + cap - normal, a - cap - normal };
			RasterizeQuad(clip, screen, [&](int32_t x, int32_t y, const float weights[4])
			{
				glm::vec4 color = Interpolate(weights, start.Color, end.Color, end.Color, start.Color);
				WriteFragment(target, x, y, color, start.EntityID);
			});
		}
	}

	void SoftwareRendererAPI::DrawUI(const UIDrawCommand& command)
	{
		SoftwareRenderTarget target = GetCurrentTarget();
		if (!target.Color)
			return;

		ClipRect clip = GetClipRect(target);
		clip.MinX = std::max(clip.MinX, static_cast<int32_t>(std::floor(command.ClipRect.x)));
		clip.MinY = std::max(clip.MinY, static_cast<int32_t>(std::floor(command.ClipRect.y)));
		clip.MaxX = std::min(clip.MaxX, static_cast<int32_t>(std::ceil(command.ClipRect.z)));
		clip.MaxY = std::min(clip.MaxY, static_cast<int32_t>(std::ceil(command.ClipRect.w)));
		if (clip.IsEmpty())
			return;

		const SoftwareTexture2D* texture = static_cast<const SoftwareTexture2D*>(command.Texture.get());
		if (texture && texture->GetSpecification().Format != ImageFormat::RGBA8)
			texture = nullptr;

		auto unpack = [](uint32_t color)
		{
			return glm::vec4(static_cast<float>(color & 0xFF), static_cast<float>((color >> 8) & 0xFF),
				static_cast<float>((color >> 16) & 0xFF), static_cast<float>((color >> 24) & 0xFF)) * (1.0f / 255.0f);
		};

		size_t vertexCount = command.Vertices.size();
		for (size_t i = 0; i + 3 <= command.Indices.size(); i += 3)
		{
			uint32_t i0 = command.Indices[i], i1 = command.Indices[i + 1], i2 = command.Indices[i + 2];
			if (i0 >= vertexCount || i1 >= vertexCount || i2 >= vertexCount)
				continue;
			const UIVertex& a = command.Vertices[i0];
			const UIVertex& b = command.Vertices[i1];
			const UIVertex& c = command.Vertices[i2];
			glm::vec4 colorA = unpack(a.Color), colorB = unpack(b.Color), colorC = unpack(c.Color);
			bool flat = a.Color == b.Color && a.Color == c.Color;

			RasterizeTriangle(clip, a.Position, b.Position, c.Position, [&](int32_t x, int32_t y, float w0, float w1, float w2)
			{
				glm::vec4 color = flat ? colorA : colorA * w0 + colorB * w1 + colorC * w2;
				if (texture)
				{
					glm::vec2 uv = a.TexCoord * w0 + b.TexCoord * w1 + c.TexCoord * w2;
					color *= texture->Sample(uv.x, uv.y);
				}
				// UI pixels are not pickable.
				WriteFragment({ target.Color, nullptr }, x, y, color, -1);
			});
		}
	}

	void SoftwareRendererAPI::Blit(const Ref<Texture2D>& source, const PixelRect& rect, TextureFilter filter, const PostProcessSettings& settings)
	{
		SoftwareRenderTarget target = GetCurrentTarget();
		if (!target.Color || !source || source->GetSpecification().Format != ImageFormat::RGBA8)
			return;

		const auto* texture = static_cast<const SoftwareTexture2D*>(source.get());
		PostProcess::Blit(texture->GetImage(), *target.Color, rect, filter == TextureFilter::Linear, settings);
	}

}
