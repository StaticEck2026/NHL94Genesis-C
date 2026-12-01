#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace Slapshot {

	// CPU-side 8-bit RGBA image, rows top to bottom, bytes in R, G, B, A order.
	struct Image
	{
		uint32_t Width = 0;
		uint32_t Height = 0;
		std::vector<uint8_t> Pixels;

		Image() = default;
		Image(uint32_t width, uint32_t height, uint32_t rgba = 0);

		bool IsValid() const { return Width > 0 && Height > 0 && Pixels.size() == static_cast<size_t>(Width) * Height * 4; }

		// Packed as 0xAABBGGRR, which is the in-memory byte order R, G, B, A on little-endian hosts.
		uint32_t GetPixel(uint32_t x, uint32_t y) const;
		void SetPixel(uint32_t x, uint32_t y, uint32_t rgba);
		void Fill(uint32_t rgba);

		[[nodiscard]] static std::optional<Image> LoadFromFile(const std::filesystem::path& path);
		[[nodiscard]] static std::optional<Image> LoadFromMemory(std::span<const uint8_t> encoded);
		[[nodiscard]] bool SavePNG(const std::filesystem::path& path) const;
		[[nodiscard]] std::vector<uint8_t> EncodePNG() const;

		// FNV-1a over dimensions and pixels; used by tests and agent tools to compare frames.
		uint64_t Hash() const;
	};

	constexpr uint32_t PackRGBA(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
	{
		return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) | (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(a) << 24);
	}

}
