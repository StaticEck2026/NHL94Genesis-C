#pragma once

#include "Slapshot/Renderer/Image.h"

#include <glm/glm.hpp>

namespace Slapshot {

	// Optional effects applied when the game image is scaled to the screen. Every back end
	// implements the same maths (PostProcess.cpp on the CPU, PostProcess.metal on the GPU).
	struct PostProcessSettings
	{
		bool CRTEnabled = false;
		// 0 = no darkening between source lines, 1 = fully black gaps.
		float ScanlineIntensity = 0.35f;
		// Strength of the RGB aperture-grille tint, 0..1.
		float MaskIntensity = 0.15f;
		// Darkening toward the corners, 0..1.
		float Vignette = 0.2f;

		bool BloomEnabled = false;
		// Luminance above which pixels bleed light, 0..1.
		float BloomThreshold = 0.6f;
		float BloomIntensity = 0.5f;
		// Blur radius in source pixels.
		float BloomRadius = 2.0f;

		bool IsAnyEnabled() const { return CRTEnabled || BloomEnabled; }
		bool operator==(const PostProcessSettings&) const = default;
	};

	// Destination rectangle in pixels, origin top-left.
	struct PixelRect
	{
		int32_t X = 0;
		int32_t Y = 0;
		uint32_t Width = 0;
		uint32_t Height = 0;

		bool operator==(const PixelRect&) const = default;
	};

	class PostProcess
	{
	public:
		// Scales `source` into `rect` of `target` (nearest or bilinear) and applies the effects.
		// Pixels of `target` outside `rect` are left untouched; `rect` is clipped to the target.
		static void Blit(const Image& source, Image& target, const PixelRect& rect, bool linearFilter, const PostProcessSettings& settings);

		// The building blocks, exposed for tests.
		static Image ExtractBloom(const Image& source, float threshold, float radius);
		static glm::vec3 ApplyCRT(glm::vec3 color, glm::vec2 uv, float sourceY, uint32_t targetX, const PostProcessSettings& settings);
	};

}
