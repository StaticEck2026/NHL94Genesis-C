#include "Slapshot/MegaDrive/Vdp.h"

#include <algorithm>
#include <bit>
#include <cstring>

// Scanline renderer. Each layer is drawn into its own line buffer (one byte per pixel: colour in bits
// 0-3, palette line in bits 4-5, priority in bit 6) and the buffers are then merged into the
// framebuffer. Nothing here allocates.

namespace Slapshot::MegaDrive {

	namespace {
		constexpr uint8_t c_PixelColorMask = 0x0F;
		constexpr uint8_t c_PixelIndexMask = 0x3F;
		constexpr uint8_t c_PixelPriority = 0x40;

		// Sprite colours that act as operators in shadow/highlight mode.
		constexpr uint8_t c_HighlightOperator = 0x3E;
		constexpr uint8_t c_ShadowOperator = 0x3F;

		// Name table and sprite attribute words share this layout.
		constexpr uint16_t c_TileFlipHorizontal = 0x0800;
		constexpr uint16_t c_TileFlipVertical = 0x1000;

		// Priority and palette bits of a name table word, moved to line buffer position.
		constexpr uint8_t TileAttributes(uint16_t entry)
		{
			return static_cast<uint8_t>((entry >> 9) & 0x70);
		}
	}

	uint32_t Vdp::GetWindowBase() const
	{
		// In H40 the window name table is 64 cells wide and bit 1 of the register is ignored.
		return (m_Registers[3] & (IsH40() ? 0x3Cu : 0x3Eu)) << 10;
	}

	uint32_t Vdp::GetSpriteTableBase() const
	{
		// In H40 the table holds 80 sprites (640 bytes) and bit 0 of the register is ignored.
		return (m_Registers[5] & (IsH40() ? 0x7Eu : 0x7Fu)) << 9;
	}

	void Vdp::GetPlaneSize(uint32_t& columns, uint32_t& rows) const
	{
		static constexpr std::array<uint32_t, 4> c_Sizes = { 32, 64, 32, 128 };
		const uint32_t horizontal = m_Registers[16] & 0x03;
		const uint32_t vertical = (m_Registers[16] >> 4) & 0x03;
		columns = c_Sizes[horizontal];
		rows = c_Sizes[vertical];

		// A name table never exceeds 8 KB, so the width limits the height. The invalid width setting
		// (binary 10) gives a 32-cell-wide plane in which every row shows row 0.
		if (horizontal == 2)
			rows = 1;
		else if (columns == 128)
			rows = 32;
		else if (columns == 64)
			rows = std::min(rows, 64u);
	}

	// Expands one 8-pixel pattern row (4 bytes at the given VRAM address) into line buffer bytes.
	void Vdp::DecodeTileRow(uint8_t* destination, uint32_t address, uint8_t attributes, bool flipHorizontal) const
	{
		const uint8_t* source = &m_VRAM[address & 0xFFFC];
		const uint32_t bits = (static_cast<uint32_t>(source[0]) << 24) | (static_cast<uint32_t>(source[1]) << 16)
			| (static_cast<uint32_t>(source[2]) << 8) | source[3];

		if (bits == 0)
		{
			std::memset(destination, attributes, 8);
			return;
		}

		if constexpr (std::endian::native == std::endian::little)
		{
			// Spread the eight nibbles into the eight bytes of a 64-bit word. The last pixel ends up in
			// the lowest byte, which on a little-endian machine is the first byte in memory: that is the
			// flipped order, and reversing the bytes gives the normal one.
			uint64_t spread = bits;
			spread = (spread | (spread << 16)) & 0x0000FFFF0000FFFFull;
			spread = (spread | (spread << 8)) & 0x00FF00FF00FF00FFull;
			spread = (spread | (spread << 4)) & 0x0F0F0F0F0F0F0F0Full;
			if (!flipHorizontal)
			{
				spread = ((spread & 0x00FF00FF00FF00FFull) << 8) | ((spread >> 8) & 0x00FF00FF00FF00FFull);
				spread = ((spread & 0x0000FFFF0000FFFFull) << 16) | ((spread >> 16) & 0x0000FFFF0000FFFFull);
				spread = (spread << 32) | (spread >> 32);
			}
			spread |= attributes * 0x0101010101010101ull;
			std::memcpy(destination, &spread, 8);
		}
		else if (flipHorizontal)
		{
			for (uint32_t i = 0; i < 8; i++)
				destination[i] = static_cast<uint8_t>(attributes | ((bits >> (i * 4)) & 0x0F));
		}
		else
		{
			for (uint32_t i = 0; i < 8; i++)
				destination[i] = static_cast<uint8_t>(attributes | ((bits >> (28 - i * 4)) & 0x0F));
		}
	}

	// Draws one line of scroll plane A (planeIndex 0) or B (planeIndex 1). The buffer pointer addresses
	// screen x = 0 and must have c_LinePadding writable bytes on both sides.
	void Vdp::RenderPlaneLine(uint8_t* buffer, uint32_t planeIndex, uint32_t line, uint32_t width) const
	{
		uint32_t planeColumns = 0;
		uint32_t planeRows = 0;
		GetPlaneSize(planeColumns, planeRows);
		const uint32_t nameBase = planeIndex == 0 ? GetPlaneABase() : GetPlaneBBase();

		// Horizontal scroll: one table entry (A word, B word) for the whole screen, per 8-line strip or
		// per line. Mode 1 is the undocumented one that only ever uses the first eight entries.
		uint32_t scrollIndex = 0;
		switch (m_Registers[11] & 0x03)
		{
			case 1: scrollIndex = line & 7; break;
			case 2: scrollIndex = line & ~7u; break;
			case 3: scrollIndex = line; break;
			default: break;
		}
		const uint32_t scrollTable = (m_Registers[13] & 0x3Fu) << 10;
		const uint32_t scrollX = ReadVRAM16(scrollTable + scrollIndex * 4 + planeIndex * 2) & 0x3FF;

		// Interlace mode 2 doubles the vertical resolution: cells are 16 lines tall and this field shows
		// every other line of them.
		const bool interlaceDouble = IsInterlaceDouble();
		const uint32_t rowShift = interlaceDouble ? 4 : 3;
		const uint32_t rowMask = (1u << rowShift) - 1;
		const uint32_t y = interlaceDouble ? line * 2 + (m_OddFrame ? 1 : 0) : line;
		const uint32_t planeMaskX = planeColumns * 8 - 1;
		const uint32_t planeMaskY = (planeRows << rowShift) - 1;
		const uint32_t tileMask = interlaceDouble ? 0x3FF : 0x7FF;
		const uint32_t tileShift = interlaceDouble ? 6 : 5;

		const bool columnScroll = (m_Registers[11] & 0x04) != 0;
		const bool h40 = IsH40();

		// The plane is drawn in 16-pixel (2-cell) columns, the unit of vertical scrolling. The columns
		// move with the low four bits of the horizontal scroll, so when those are not zero a partial
		// column shows at the left edge. It has no VSRAM entry of its own.
		const int32_t fine = static_cast<int32_t>(scrollX & 15);
		const int32_t columns = static_cast<int32_t>(width / 16);
		for (int32_t column = fine ? -1 : 0; column < columns; column++)
		{
			uint32_t scrollY;
			if (!columnScroll)
				scrollY = m_VSRAM[planeIndex];
			else if (column >= 0)
				scrollY = m_VSRAM[static_cast<uint32_t>(column) * 2 + planeIndex];
			else
			{
				// Partial left column in 2-cell mode. In H40 the chip reads the last two VSRAM entries
				// ANDed together (this varies between chip revisions); in H32 it reads as zero.
				scrollY = h40 ? static_cast<uint32_t>(m_VSRAM[38] & m_VSRAM[39]) : 0u;
			}

			const uint32_t planeY = (y + scrollY) & planeMaskY;
			const uint32_t nameRow = (planeY >> rowShift) * planeColumns;
			const uint32_t patternRow = planeY & rowMask;
			const int32_t screenX = fine + column * 16;

			for (int32_t cell = 0; cell < 2; cell++)
			{
				const int32_t cellX = screenX + cell * 8;
				const uint32_t planeX = (static_cast<uint32_t>(cellX) - scrollX) & planeMaskX;
				const uint16_t entry = ReadVRAM16(nameBase + (nameRow + (planeX >> 3)) * 2);
				const uint32_t row = (entry & c_TileFlipVertical) ? patternRow ^ rowMask : patternRow;
				const uint32_t address = ((entry & tileMask) << tileShift) + row * 4;
				DecodeTileRow(buffer + cellX, address, TileAttributes(entry), (entry & c_TileFlipHorizontal) != 0);
			}
		}
	}

	// Pixel range [start, end) of the line that shows the window instead of plane A. Both are multiples
	// of 16.
	void Vdp::GetWindowRange(uint32_t line, uint32_t width, uint32_t& start, uint32_t& end) const
	{
		// Register 18: the window covers whole lines above (or, with bit 7, from) the given cell row.
		const uint32_t verticalSplit = (m_Registers[18] & 0x1Fu) * 8;
		const bool down = (m_Registers[18] & 0x80) != 0;
		if (down ? line >= verticalSplit : line < verticalSplit)
		{
			start = 0;
			end = width;
			return;
		}

		// Register 17: on the remaining lines it covers the columns left of (or, with bit 7, from) the
		// given position, counted in 2-cell units.
		const uint32_t horizontalSplit = std::min((m_Registers[17] & 0x1Fu) * 16, width);
		if (m_Registers[17] & 0x80)
		{
			start = horizontalSplit;
			end = width;
		}
		else
		{
			start = 0;
			end = horizontalSplit;
		}
	}

	// Draws the window plane over [start, end) of the plane A line buffer. The window never scrolls.
	void Vdp::RenderWindowLine(uint8_t* buffer, uint32_t line, uint32_t start, uint32_t end) const
	{
		const bool interlaceDouble = IsInterlaceDouble();
		const uint32_t rowShift = interlaceDouble ? 4 : 3;
		const uint32_t rowMask = (1u << rowShift) - 1;
		const uint32_t y = interlaceDouble ? line * 2 + (m_OddFrame ? 1 : 0) : line;
		const uint32_t tileMask = interlaceDouble ? 0x3FF : 0x7FF;
		const uint32_t tileShift = interlaceDouble ? 6 : 5;

		// The window name table is 64 cells wide in H40 and 32 in H32, always 32 rows.
		const uint32_t tableColumns = IsH40() ? 64 : 32;
		const uint32_t nameRow = GetWindowBase() + ((y >> rowShift) & 31) * tableColumns * 2;
		const uint32_t patternRow = y & rowMask;

		for (uint32_t x = start; x < end; x += 8)
		{
			const uint16_t entry = ReadVRAM16(nameRow + (x >> 3) * 2);
			const uint32_t row = (entry & c_TileFlipVertical) ? patternRow ^ rowMask : patternRow;
			const uint32_t address = ((entry & tileMask) << tileShift) + row * 4;
			DecodeTileRow(buffer + x, address, TileAttributes(entry), (entry & c_TileFlipHorizontal) != 0);
		}
	}

	// Draws the sprites that cross this line into the sprite line buffer (0 = no sprite pixel) and updates
	// the overflow and collision flags.
	//
	// The table is read from VRAM as it is now. The real chip works from an internal copy of the Y, size
	// and link words that is updated by VRAM writes (so it can go stale when the table is moved), and
	// picks the sprites for a line during the line before; neither is modelled.
	void Vdp::RenderSpriteLine(uint8_t* buffer, uint32_t line, uint32_t width)
	{
		std::memset(buffer, 0, width);

		const bool h40 = IsH40();
		const uint32_t maxSprites = h40 ? 80 : 64;
		const uint32_t maxSpritesOnLine = h40 ? 20 : 16;
		uint32_t pixelsLeft = h40 ? 320 : 256;
		const uint32_t table = GetSpriteTableBase();

		const bool interlaceDouble = IsInterlaceDouble();
		const uint32_t rowShift = interlaceDouble ? 4 : 3;
		const uint32_t rowMask = (1u << rowShift) - 1;
		const int32_t y = static_cast<int32_t>(interlaceDouble ? line * 2 + (m_OddFrame ? 1 : 0) : line);
		const uint32_t tileMask = interlaceDouble ? 0x3FF : 0x7FF;
		const uint32_t tileShift = interlaceDouble ? 6 : 5;

		uint32_t spritesOnLine = 0;
		bool masked = false;
		bool dotOverflow = false;
		uint32_t index = 0;

		// The visit count bounds the walk, so a link loop cannot hang the renderer.
		for (uint32_t visited = 0; visited < maxSprites; visited++)
		{
			const uint32_t entryAddress = table + index * 8;
			const uint16_t sizeAndLink = ReadVRAM16(entryAddress + 2);
			const uint32_t verticalCells = ((sizeAndLink >> 8) & 3) + 1;
			const uint32_t horizontalCells = ((sizeAndLink >> 10) & 3) + 1;
			const uint32_t link = sizeAndLink & 0x7F;

			const uint16_t rawY = ReadVRAM16(entryAddress);
			const int32_t spriteY = interlaceDouble ? static_cast<int32_t>(rawY & 0x3FF) - 256 : static_cast<int32_t>(rawY & 0x1FF) - 128;
			const int32_t spriteHeight = static_cast<int32_t>(verticalCells << rowShift);
			const int32_t rowInSprite = y - spriteY;

			if (rowInSprite >= 0 && rowInSprite < spriteHeight)
			{
				if (spritesOnLine == maxSpritesOnLine)
				{
					m_SpriteOverflow = true;
					break;
				}
				spritesOnLine++;

				const uint32_t rawX = ReadVRAM16(entryAddress + 6) & 0x1FF;
				// A sprite at x = 0 hides every later sprite on the line. It only works when another
				// sprite precedes it on this line, or when the previous line ran out of sprite pixels.
				if (rawX == 0 && (spritesOnLine > 1 || m_PreviousLineDotOverflow))
					masked = true;

				// Sprites use up the line's pixel budget whether or not they are visible; the one that
				// exhausts it is cut off.
				const uint32_t spriteWidth = horizontalCells * 8;
				uint32_t drawWidth = spriteWidth;
				if (spriteWidth > pixelsLeft)
				{
					drawWidth = pixelsLeft;
					dotOverflow = true;
				}
				pixelsLeft -= drawWidth;

				if (!masked && rawX != 0)
				{
					const uint16_t name = ReadVRAM16(entryAddress + 4);
					const uint8_t attributes = TileAttributes(name);
					const bool flipHorizontal = (name & c_TileFlipHorizontal) != 0;
					const uint32_t row = static_cast<uint32_t>((name & c_TileFlipVertical) ? spriteHeight - 1 - rowInSprite : rowInSprite);
					const uint32_t cellRow = row >> rowShift;
					const uint32_t patternRow = row & rowMask;
					const int32_t spriteX = static_cast<int32_t>(rawX) - 128;

					// Patterns are stored column by column.
					for (uint32_t cell = 0; cell * 8 < drawWidth; cell++)
					{
						const uint32_t cellColumn = flipHorizontal ? horizontalCells - 1 - cell : cell;
						const uint32_t tile = (name + cellColumn * verticalCells + cellRow) & tileMask;
						uint8_t pixels[8];
						DecodeTileRow(pixels, (tile << tileShift) + patternRow * 4, attributes, flipHorizontal);

						const uint32_t count = std::min(8u, drawWidth - cell * 8);
						for (uint32_t i = 0; i < count; i++)
						{
							const int32_t x = spriteX + static_cast<int32_t>(cell * 8 + i);
							if (x < 0 || x >= static_cast<int32_t>(width) || (pixels[i] & c_PixelColorMask) == 0)
								continue;
							// The first sprite in the list to put an opaque pixel somewhere keeps it; a
							// second opaque pixel on the same spot is a collision.
							if (buffer[x] != 0)
								m_SpriteCollision = true;
							else
								buffer[x] = pixels[i];
						}
					}
				}

				if (dotOverflow)
					break;
			}

			if (link == 0 || link >= maxSprites)
				break;
			index = link;
		}

		m_PreviousLineDotOverflow = dotOverflow;
	}

	void Vdp::RenderLine(uint32_t line)
	{
		uint32_t* out = &m_Framebuffer[line * MaxWidth];
		const uint32_t width = GetDisplayWidth();
		const uint8_t backdrop = m_Registers[7] & c_PixelIndexMask;

		// With the display switched off the whole line shows the backdrop colour. Mode 4 is not
		// implemented and is shown the same way.
		if (!IsDisplayEnabled() || !IsMode5())
		{
			std::fill(out, out + width, m_ColorLut[backdrop]);
			m_PreviousLineDotOverflow = false;
			return;
		}

		uint8_t planeABuffer[c_LineBufferSize];
		uint8_t planeBBuffer[c_LineBufferSize];
		uint8_t spriteBuffer[c_LineBufferSize];
		uint8_t* const planeA = planeABuffer + c_LinePadding;
		uint8_t* const planeB = planeBBuffer + c_LinePadding;
		uint8_t* const sprites = spriteBuffer + c_LinePadding;

		if (m_LayerEnabled[static_cast<size_t>(Layer::PlaneB)])
			RenderPlaneLine(planeB, 1, line, width);
		else
			std::memset(planeB, 0, width);

		// The window replaces plane A over its range; plane A is not drawn underneath it.
		uint32_t windowStart = 0;
		uint32_t windowEnd = 0;
		GetWindowRange(line, width, windowStart, windowEnd);
		const bool windowCoversLine = windowStart == 0 && windowEnd == width;
		if (m_LayerEnabled[static_cast<size_t>(Layer::PlaneA)] && !windowCoversLine)
			RenderPlaneLine(planeA, 0, line, width);
		else
			std::memset(planeA, 0, width);
		if (windowStart < windowEnd)
		{
			if (m_LayerEnabled[static_cast<size_t>(Layer::Window)])
				RenderWindowLine(planeA, line, windowStart, windowEnd);
			else
				std::memset(planeA + windowStart, 0, windowEnd - windowStart);
		}

		if (m_LayerEnabled[static_cast<size_t>(Layer::Sprites)])
		{
			RenderSpriteLine(sprites, line, width);
		}
		else
		{
			std::memset(sprites, 0, width);
			m_PreviousLineDotOverflow = false;
		}

		// Merge. From front to back: high priority sprites, plane A, plane B, then the same three at low
		// priority, then the backdrop. Colour 0 of any palette line is transparent. Each opaque pixel
		// gets a key (priority bit, then layer order, then the pixel itself) and the largest key wins.
		const uint32_t* const colors = m_ColorLut.data();
		if ((m_Registers[12] & 0x08) == 0)
		{
			for (uint32_t x = 0; x < width; x++)
			{
				const uint32_t b = planeB[x];
				const uint32_t a = planeA[x];
				const uint32_t s = sprites[x];
				const uint32_t keyB = (b & c_PixelColorMask) ? ((b & c_PixelPriority) << 4) | 0x100u | b : 0u;
				const uint32_t keyA = (a & c_PixelColorMask) ? ((a & c_PixelPriority) << 4) | 0x200u | a : 0u;
				const uint32_t keyS = s ? ((s & c_PixelPriority) << 4) | 0x300u | s : 0u;
				const uint32_t key = std::max(std::max(keyB, keyA), keyS);
				const uint32_t pixel = key ? key : backdrop;
				out[x] = colors[pixel & c_PixelIndexMask];
			}
		}
		else
		{
			// Shadow / highlight mode:
			//  * A pixel is shadowed unless the plane A or plane B cell under it has its priority bit
			//    set (the cell's bit counts even where the cell itself is transparent).
			//  * A sprite pixel that is in front is drawn at normal intensity if the sprite has
			//    priority or the pixel is colour 14 of palette lines 0-2; otherwise it takes the
			//    shadowing of the planes under it.
			//  * Sprite colours 14 and 15 of palette line 3 are not drawn. Where such a pixel would be
			//    in front it brightens (14) or shadows (15) whatever lies behind it instead.
			for (uint32_t x = 0; x < width; x++)
			{
				const uint8_t b = planeB[x];
				const uint8_t a = planeA[x];
				const uint8_t s = sprites[x];
				const uint32_t rankB = (b & c_PixelColorMask) ? (b & c_PixelPriority) + 1u : 0u;
				const uint32_t rankA = (a & c_PixelColorMask) ? (a & c_PixelPriority) + 2u : 0u;
				const uint32_t rankS = s ? (s & c_PixelPriority) + 3u : 0u;

				uint8_t pixel = rankB ? b : backdrop;
				uint32_t rank = rankB;
				if (rankA > rank)
				{
					rank = rankA;
					pixel = a;
				}

				// 0 = normal, 1 = shadow, 2 = highlight (the order of the colour table).
				uint32_t intensity = ((a | b) & c_PixelPriority) ? 0u : 1u;
				if (rankS > rank)
				{
					const uint8_t spriteIndex = s & c_PixelIndexMask;
					if (spriteIndex == c_HighlightOperator)
					{
						intensity = intensity == 1 ? 0u : 2u;
					}
					else if (spriteIndex == c_ShadowOperator)
					{
						intensity = 1;
					}
					else
					{
						pixel = s;
						if ((s & c_PixelPriority) || (s & c_PixelColorMask) == 0x0E)
							intensity = 0;
					}
				}
				out[x] = colors[intensity * CRAMSize + (pixel & c_PixelIndexMask)];
			}
		}

		// Register 0 bit 5 blanks the leftmost cell to the backdrop colour.
		if (m_Registers[0] & 0x20)
			std::fill(out, out + 8, colors[backdrop]);
	}

}
