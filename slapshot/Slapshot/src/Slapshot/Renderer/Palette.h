#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Renderer/Image.h"
#include "Slapshot/Renderer/Texture.h"

#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace Slapshot {

	// A set of 16-colour palette lines (CRAM style) for palette-indexed sprites and tilemaps.
	// Changing a colour recolours everything drawn with that palette line on the next frame,
	// which is how palette swaps, fades and colour cycling are done.
	class Palette
	{
	public:
		static constexpr uint32_t ColorsPerRow = 16;
		static constexpr uint32_t MaxRows = 256;

		// By convention colour 0 of every row is transparent, as on the Mega Drive.
		explicit Palette(uint32_t rows = 4);

		uint32_t GetRowCount() const { return m_Rows; }

		// Colours are packed as 0xAABBGGRR. Out-of-range reads return 0; out-of-range writes are ignored.
		uint32_t GetColor(uint32_t row, uint32_t index) const;
		void SetColor(uint32_t row, uint32_t index, uint32_t rgba);
		void SetRow(uint32_t row, std::span<const uint32_t> colors);
		// Copies one row over another (palette swap).
		void CopyRow(uint32_t sourceRow, uint32_t destinationRow);
		// Rotates colours [first, last] of a row by `steps` positions (colour cycling).
		void RotateRow(uint32_t row, uint32_t first, uint32_t last, int32_t steps);

		// Loads the Mega Drive's 64-entry colour RAM (9-bit BGR words, 0000BBB0GGG0RRR0) into rows 0-3.
		void SetFromCRAM(std::span<const uint16_t> cram);
		// 9-bit Mega Drive colour -> RGBA (opaque).
		static uint32_t ColorFromCRAM(uint16_t value);

		// The 16 x rows RGBA texture the renderer samples. Re-uploaded lazily after changes.
		const Ref<Texture2D>& GetTexture();

		// Converts an RGBA image to indices into `row`: each pixel becomes the index of the nearest
		// palette colour; pixels with alpha below 128 become index 0.
		std::vector<uint8_t> IndexImage(const Image& image, uint32_t row) const;

		// JSON: { "Rows": [ ["#RRGGBB" or "#RRGGBBAA", ... up to 16], ... ] }
		[[nodiscard]] static Ref<Palette> LoadFromFile(const std::filesystem::path& path);
		[[nodiscard]] bool SaveToFile(const std::filesystem::path& path) const;
	private:
		uint32_t m_Rows;
		std::vector<uint32_t> m_Colors;
		Ref<Texture2D> m_Texture;
		bool m_Dirty = true;
	};

}
