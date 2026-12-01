#include "Slapshot/Renderer/PostProcess.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Slapshot {

	namespace {

		glm::vec3 FetchRGB(const Image& image, int32_t x, int32_t y)
		{
			x = std::clamp(x, 0, static_cast<int32_t>(image.Width) - 1);
			y = std::clamp(y, 0, static_cast<int32_t>(image.Height) - 1);
			const uint8_t* pixel = &image.Pixels[(static_cast<size_t>(y) * image.Width + static_cast<size_t>(x)) * 4];
			return glm::vec3(pixel[0], pixel[1], pixel[2]) * (1.0f / 255.0f);
		}

		glm::vec3 SampleRGB(const Image& image, glm::vec2 uv, bool linear)
		{
			float x = uv.x * static_cast<float>(image.Width);
			float y = uv.y * static_cast<float>(image.Height);
			if (!linear)
				return FetchRGB(image, static_cast<int32_t>(std::floor(x)), static_cast<int32_t>(std::floor(y)));

			x -= 0.5f;
			y -= 0.5f;
			float floorX = std::floor(x), floorY = std::floor(y);
			float fractionX = x - floorX, fractionY = y - floorY;
			int32_t x0 = static_cast<int32_t>(floorX), y0 = static_cast<int32_t>(floorY);
			glm::vec3 top = glm::mix(FetchRGB(image, x0, y0), FetchRGB(image, x0 + 1, y0), fractionX);
			glm::vec3 bottom = glm::mix(FetchRGB(image, x0, y0 + 1), FetchRGB(image, x0 + 1, y0 + 1), fractionX);
			return glm::mix(top, bottom, fractionY);
		}

		uint8_t ToByte(float value)
		{
			return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
		}

	}

	glm::vec3 PostProcess::ApplyCRT(glm::vec3 color, glm::vec2 uv, float sourceY, uint32_t targetX, const PostProcessSettings& settings)
	{
		// Scanlines: brightest at the centre of each source line, darkest at the boundary between lines.
		float phase = sourceY - std::floor(sourceY);
		float beam = 0.5f - 0.5f * std::cos(2.0f * std::numbers::pi_v<float> * phase);
		color *= 1.0f - settings.ScanlineIntensity * (1.0f - beam);

		// Aperture grille: every output column favours one of R, G, B.
		glm::vec3 mask(1.0f - settings.MaskIntensity);
		mask[static_cast<glm::length_t>(targetX % 3)] = 1.0f;
		color *= mask;

		// Vignette: the squared distance from the centre reaches 0.5 in the corners.
		glm::vec2 centered = uv - glm::vec2(0.5f);
		color *= 1.0f - settings.Vignette * glm::dot(centered, centered) * 2.0f;

		return color;
	}

	Image PostProcess::ExtractBloom(const Image& source, float threshold, float radius)
	{
		Image result(source.Width, source.Height, PackRGBA(0, 0, 0));
		if (!source.IsValid())
			return result;

		size_t pixelCount = static_cast<size_t>(source.Width) * source.Height;
		std::vector<glm::vec3> bright(pixelCount);
		for (size_t i = 0; i < pixelCount; i++)
		{
			const uint8_t* pixel = &source.Pixels[i * 4];
			glm::vec3 color = glm::vec3(pixel[0], pixel[1], pixel[2]) * (1.0f / 255.0f);
			float luminance = glm::dot(color, glm::vec3(0.2126f, 0.7152f, 0.0722f));
			float excess = std::max(0.0f, luminance - threshold);
			bright[i] = luminance > 0.0f ? color * (excess / luminance) : glm::vec3(0.0f);
		}

		// Separable Gaussian with sigma = radius.
		float sigma = std::max(radius, 0.01f);
		int32_t halfSize = std::clamp(static_cast<int32_t>(std::ceil(sigma * 2.0f)), 1, 32);
		std::vector<float> kernel(static_cast<size_t>(halfSize) * 2 + 1);
		float kernelSum = 0.0f;
		for (int32_t i = -halfSize; i <= halfSize; i++)
		{
			float weight = std::exp(-static_cast<float>(i * i) / (2.0f * sigma * sigma));
			kernel[static_cast<size_t>(i + halfSize)] = weight;
			kernelSum += weight;
		}
		for (float& weight : kernel)
			weight /= kernelSum;

		int32_t width = static_cast<int32_t>(source.Width);
		int32_t height = static_cast<int32_t>(source.Height);
		std::vector<glm::vec3> horizontal(pixelCount);
		for (int32_t y = 0; y < height; y++)
		{
			for (int32_t x = 0; x < width; x++)
			{
				glm::vec3 sum(0.0f);
				for (int32_t k = -halfSize; k <= halfSize; k++)
					sum += bright[static_cast<size_t>(y) * source.Width + static_cast<size_t>(std::clamp(x + k, 0, width - 1))] * kernel[static_cast<size_t>(k + halfSize)];
				horizontal[static_cast<size_t>(y) * source.Width + static_cast<size_t>(x)] = sum;
			}
		}
		for (int32_t y = 0; y < height; y++)
		{
			for (int32_t x = 0; x < width; x++)
			{
				glm::vec3 sum(0.0f);
				for (int32_t k = -halfSize; k <= halfSize; k++)
					sum += horizontal[static_cast<size_t>(std::clamp(y + k, 0, height - 1)) * source.Width + static_cast<size_t>(x)] * kernel[static_cast<size_t>(k + halfSize)];
				result.SetPixel(static_cast<uint32_t>(x), static_cast<uint32_t>(y), PackRGBA(ToByte(sum.r), ToByte(sum.g), ToByte(sum.b)));
			}
		}
		return result;
	}

	void PostProcess::Blit(const Image& source, Image& target, const PixelRect& rect, bool linearFilter, const PostProcessSettings& settings)
	{
		if (!source.IsValid() || !target.IsValid() || rect.Width == 0 || rect.Height == 0)
			return;

		int32_t minX = std::max(rect.X, 0);
		int32_t minY = std::max(rect.Y, 0);
		int64_t maxX64 = std::min<int64_t>(static_cast<int64_t>(rect.X) + rect.Width, target.Width);
		int64_t maxY64 = std::min<int64_t>(static_cast<int64_t>(rect.Y) + rect.Height, target.Height);
		if (minX >= maxX64 || minY >= maxY64)
			return;
		int32_t maxX = static_cast<int32_t>(maxX64);
		int32_t maxY = static_cast<int32_t>(maxY64);

		Image bloom;
		if (settings.BloomEnabled)
			bloom = ExtractBloom(source, settings.BloomThreshold, settings.BloomRadius);

		float inverseWidth = 1.0f / static_cast<float>(rect.Width);
		float inverseHeight = 1.0f / static_cast<float>(rect.Height);

		for (int32_t y = minY; y < maxY; y++)
		{
			float v = (static_cast<float>(y - rect.Y) + 0.5f) * inverseHeight;
			for (int32_t x = minX; x < maxX; x++)
			{
				glm::vec2 uv((static_cast<float>(x - rect.X) + 0.5f) * inverseWidth, v);
				glm::vec3 color = SampleRGB(source, uv, linearFilter);

				if (settings.BloomEnabled)
					color += SampleRGB(bloom, uv, true) * settings.BloomIntensity;
				if (settings.CRTEnabled)
					color = ApplyCRT(color, uv, v * static_cast<float>(source.Height), static_cast<uint32_t>(x), settings);

				target.SetPixel(static_cast<uint32_t>(x), static_cast<uint32_t>(y), PackRGBA(ToByte(color.r), ToByte(color.g), ToByte(color.b)));
			}
		}
	}

}
