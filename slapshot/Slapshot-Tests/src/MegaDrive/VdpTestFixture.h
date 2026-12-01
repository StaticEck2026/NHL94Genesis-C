#pragma once

#include "Slapshot/MegaDrive/Vdp.h"

#include <array>
#include <initializer_list>
#include <vector>

// Shared scaffolding for the VDP tests: a mock 68000 bus and a fixture that builds small scenes through
// the VDP's port interface, exactly as a program on the console would.

namespace Slapshot::MegaDrive::VdpTest {

	class MockVdpBus : public VdpBus
	{
	public:
		// A value that identifies the address it was read from.
		static uint16_t WordAt(uint32_t address)
		{
			return static_cast<uint16_t>((address >> 1) * 0x0101u + (address >> 12) + 0x0E21u);
		}

		uint16_t ReadDmaWord(uint32_t address) override
		{
			Addresses.push_back(address);
			return WordAt(address);
		}

		std::vector<uint32_t> Addresses;
	};

	struct VdpFixture
	{
		// Layout used by every scene.
		static constexpr uint32_t PlaneABase = 0xC000;
		static constexpr uint32_t PlaneBBase = 0xE000;
		static constexpr uint32_t WindowBase = 0xB000;
		static constexpr uint32_t SpriteBase = 0xA800;
		static constexpr uint32_t HScrollBase = 0xAC00;

		// Name table / sprite attribute bits.
		static constexpr uint16_t Priority = 0x8000;
		static constexpr uint16_t VFlip = 0x1000;
		static constexpr uint16_t HFlip = 0x0800;
		static constexpr uint16_t Palette(uint32_t line) { return static_cast<uint16_t>(line << 13); }

		// Tile 16 has a different colour in each corner so flips can be told apart.
		static constexpr uint32_t CornerTile = 16;

		Vdp Video;
		MockVdpBus Bus;

		explicit VdpFixture(bool h40 = true)
		{
			Video.SetBus(&Bus);
			Reg(0, 0x04);
			Reg(1, 0x44);                    // display on, mode 5
			Reg(2, PlaneABase >> 10);
			Reg(3, WindowBase >> 10);
			Reg(4, PlaneBBase >> 13);
			Reg(5, SpriteBase >> 9);
			Reg(7, 0x00);
			Reg(10, 0xFF);
			Reg(11, 0x00);
			Reg(12, h40 ? 0x81 : 0x00);
			Reg(13, HScrollBase >> 10);
			Reg(15, 0x02);
			Reg(16, 0x01);                   // 64 x 32 cells
			Reg(17, 0x00);
			Reg(18, 0x00);
			LoadPalette();
			LoadTiles();
		}

		// A distinct colour for every CRAM entry. No channel combination is black, so the shadow,
		// normal and highlight versions of an entry always differ.
		static uint16_t CramColor(uint32_t index)
		{
			const uint32_t red = index & 7;
			const uint32_t green = (index >> 3) & 7;
			const uint32_t blue = ((index * 5 + 3) % 7) + 1;
			return static_cast<uint16_t>((blue << 9) | (green << 5) | (red << 1));
		}

		static uint32_t Rgba(uint32_t index, Vdp::ColorIntensity intensity = Vdp::ColorIntensity::Normal)
		{
			return Vdp::ColorToRGBA(CramColor(index), intensity);
		}

		void Reg(uint32_t index, uint32_t value)
		{
			Video.WriteControl(static_cast<uint16_t>(0x8000 | (index << 8) | (value & 0xFF)));
		}

		void Command(uint32_t code, uint32_t address)
		{
			Video.WriteControl(static_cast<uint16_t>(((code & 0x03) << 14) | (address & 0x3FFF)));
			Video.WriteControl(static_cast<uint16_t>(((code & 0x3C) << 2) | ((address >> 14) & 0x03)));
		}

		void SetVramWrite(uint32_t address) { Command(0x01, address); }
		void SetVramRead(uint32_t address) { Command(0x00, address); }
		void SetCramWrite(uint32_t address) { Command(0x03, address); }
		void SetCramRead(uint32_t address) { Command(0x08, address); }
		void SetVsramWrite(uint32_t address) { Command(0x05, address); }
		void SetVsramRead(uint32_t address) { Command(0x04, address); }

		void VramWord(uint32_t address, uint16_t value)
		{
			SetVramWrite(address);
			Video.WriteData(value);
		}

		void VramWords(uint32_t address, std::initializer_list<uint16_t> values)
		{
			SetVramWrite(address);
			for (const uint16_t value : values)
				Video.WriteData(value);
		}

		void Cram(uint32_t index, uint16_t value)
		{
			SetCramWrite(index * 2);
			Video.WriteData(value);
		}

		void Vsram(uint32_t index, uint16_t value)
		{
			SetVsramWrite(index * 2);
			Video.WriteData(value);
		}

		void LoadPalette()
		{
			SetCramWrite(0);
			for (uint32_t i = 0; i < 64; i++)
				Video.WriteData(CramColor(i));
		}

		// Eight rows of eight pixels, one hex digit per pixel, leftmost pixel in the top digit.
		void Tile(uint32_t tile, const std::array<uint32_t, 8>& rows)
		{
			SetVramWrite(tile * 32);
			for (const uint32_t row : rows)
			{
				Video.WriteData(static_cast<uint16_t>(row >> 16));
				Video.WriteData(static_cast<uint16_t>(row));
			}
		}

		void SolidTile(uint32_t tile, uint32_t color)
		{
			const uint32_t row = color * 0x11111111u;
			Tile(tile, { row, row, row, row, row, row, row, row });
		}

		// Tiles 1-15 are solid colour 1-15; tile 16 is the corner tile:
		// top left 1, top right 2, bottom left 3, bottom right 4, everything else 5.
		void LoadTiles()
		{
			for (uint32_t color = 1; color < 16; color++)
				SolidTile(color, color);
			Tile(CornerTile, { 0x15555552, 0x55555555, 0x55555555, 0x55555555, 0x55555555, 0x55555555, 0x55555555, 0x35555554 });
		}

		void Cell(uint32_t base, uint32_t planeColumns, uint32_t column, uint32_t row, uint16_t entry)
		{
			VramWord(base + (row * planeColumns + column) * 2, entry);
		}

		// Cells of the default 64-wide tables.
		void CellA(uint32_t column, uint32_t row, uint16_t entry) { Cell(PlaneABase, 64, column, row, entry); }
		void CellB(uint32_t column, uint32_t row, uint16_t entry) { Cell(PlaneBBase, 64, column, row, entry); }
		void CellW(uint32_t column, uint32_t row, uint16_t entry) { Cell(WindowBase, 64, column, row, entry); }

		void FillCells(uint32_t base, uint32_t count, uint16_t entry)
		{
			SetVramWrite(base);
			for (uint32_t i = 0; i < count; i++)
				Video.WriteData(entry);
		}

		// Scroll values for one entry of the horizontal scroll table (entry = line number in per-line mode).
		void HScroll(uint32_t entry, uint16_t planeA, uint16_t planeB)
		{
			VramWords(HScrollBase + entry * 4, { planeA, planeB });
		}

		// Screen coordinates; cells are the sprite's size in 8-pixel units.
		void Sprite(uint32_t index, int32_t x, int32_t y, uint32_t horizontalCells, uint32_t verticalCells, uint32_t link, uint16_t name)
		{
			VramWords(SpriteBase + index * 8,
				{
					static_cast<uint16_t>(y + 128),
					static_cast<uint16_t>(((horizontalCells - 1) << 10) | ((verticalCells - 1) << 8) | link),
					name,
					static_cast<uint16_t>(x + 128)
				});
		}

		void RunLine()
		{
			Video.BeginLine();
			Video.EnterHBlank();
			Video.EndLine();
		}

		void RunLines(uint32_t count)
		{
			for (uint32_t i = 0; i < count; i++)
				RunLine();
		}

		// Runs to the start of the next frame (a whole frame when called at line 0).
		void RunFrame()
		{
			do
			{
				RunLine();
			} while (Video.GetLine() != 0);
		}

		uint32_t Pixel(uint32_t x, uint32_t y) const
		{
			return Video.GetFramebuffer()[y * Vdp::MaxWidth + x];
		}

		std::vector<uint32_t> CopyFrame() const
		{
			const uint32_t* frame = Video.GetFramebuffer();
			return std::vector<uint32_t>(frame, frame + Vdp::MaxWidth * Vdp::MaxHeight);
		}
	};

}
