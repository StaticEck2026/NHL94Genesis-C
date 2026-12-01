#include "VdpTestFixture.h"

#include <doctest/doctest.h>

#include <random>

using namespace Slapshot::MegaDrive;
using namespace Slapshot::MegaDrive::VdpTest;

namespace {
	using Intensity = Vdp::ColorIntensity;

	constexpr uint16_t Priority = VdpFixture::Priority;
	constexpr uint16_t HFlip = VdpFixture::HFlip;
	constexpr uint16_t VFlip = VdpFixture::VFlip;
	constexpr uint32_t CornerTile = VdpFixture::CornerTile;
	// Left half transparent, right half colour 6.
	constexpr uint32_t HalfTile = 17;

	constexpr uint16_t c_StatusSpriteOverflow = 0x0040;
	constexpr uint16_t c_StatusSpriteCollision = 0x0020;

	constexpr uint16_t Pal(uint32_t line) { return VdpFixture::Palette(line); }
	uint32_t Rgba(uint32_t index, Intensity intensity = Intensity::Normal) { return VdpFixture::Rgba(index, intensity); }

	bool InRect(uint32_t x, uint32_t y, int32_t left, int32_t top, int32_t width, int32_t height)
	{
		const int32_t sx = static_cast<int32_t>(x);
		const int32_t sy = static_cast<int32_t>(y);
		return sx >= left && sx < left + width && sy >= top && sy < top + height;
	}

	// Compares every pixel of the visible picture with expected(x, y).
	template<typename Expected>
	void CheckFrame(const VdpFixture& f, Expected&& expected)
	{
		const uint32_t width = f.Video.GetDisplayWidth();
		const uint32_t height = f.Video.GetDisplayHeight();
		uint32_t mismatches = 0;
		uint32_t firstX = 0;
		uint32_t firstY = 0;
		uint32_t firstActual = 0;
		uint32_t firstExpected = 0;
		for (uint32_t y = 0; y < height; y++)
		{
			for (uint32_t x = 0; x < width; x++)
			{
				const uint32_t actual = f.Pixel(x, y);
				const uint32_t wanted = expected(x, y);
				if (actual == wanted)
					continue;
				if (mismatches == 0)
				{
					firstX = x;
					firstY = y;
					firstActual = actual;
					firstExpected = wanted;
				}
				mismatches++;
			}
		}
		CAPTURE(firstX);
		CAPTURE(firstY);
		CAPTURE(firstActual);
		CAPTURE(firstExpected);
		CHECK(mismatches == 0);
	}

	void LoadHalfTile(VdpFixture& f)
	{
		f.Tile(HalfTile, { 0x00006666, 0x00006666, 0x00006666, 0x00006666, 0x00006666, 0x00006666, 0x00006666, 0x00006666 });
	}

	// Expected colour index at each corner of the corner tile for a flip combination:
	// top left, top right, bottom left, bottom right.
	std::array<uint32_t, 4> CornerColors(uint16_t flips)
	{
		std::array<uint32_t, 4> colors = { 1, 2, 3, 4 };
		if (flips & HFlip)
		{
			std::swap(colors[0], colors[1]);
			std::swap(colors[2], colors[3]);
		}
		if (flips & VFlip)
		{
			std::swap(colors[0], colors[2]);
			std::swap(colors[1], colors[3]);
		}
		return colors;
	}

	void CheckCornerTileAt(const VdpFixture& f, uint32_t x, uint32_t y, uint16_t flips, uint32_t palette)
	{
		const auto colors = CornerColors(flips);
		CHECK(f.Pixel(x, y) == Rgba(palette * 16 + colors[0]));
		CHECK(f.Pixel(x + 7, y) == Rgba(palette * 16 + colors[1]));
		CHECK(f.Pixel(x, y + 7) == Rgba(palette * 16 + colors[2]));
		CHECK(f.Pixel(x + 7, y + 7) == Rgba(palette * 16 + colors[3]));
		CHECK(f.Pixel(x + 3, y + 4) == Rgba(palette * 16 + 5));
	}

	const uint16_t c_AllFlips[] = { 0, HFlip, VFlip, static_cast<uint16_t>(HFlip | VFlip) };
}

TEST_SUITE("Vdp rendering")
{
	TEST_CASE("Colours convert to RGBA with red in the low byte and opaque alpha")
	{
		CHECK(Vdp::ColorToRGBA(0x000E) == 0xFF0000FFu);
		CHECK(Vdp::ColorToRGBA(0x00E0) == 0xFF00FF00u);
		CHECK(Vdp::ColorToRGBA(0x0E00) == 0xFFFF0000u);
		CHECK(Vdp::ColorToRGBA(0x0000) == 0xFF000000u);
		// Bits outside the nine colour bits are ignored.
		CHECK(Vdp::ColorToRGBA(0xF111) == 0xFF000000u);

		const uint32_t red = Vdp::ColorToRGBA(0x000E);
		const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&red);
		CHECK(bytes[0] == 0xFF);
		CHECK(bytes[1] == 0x00);
		CHECK(bytes[2] == 0x00);
		CHECK(bytes[3] == 0xFF);
	}

	TEST_CASE("Each colour level maps to the documented normal, shadow and highlight intensity")
	{
		const uint32_t normal[] = { 0, 36, 73, 109, 146, 182, 219, 255 };
		const uint32_t shadow[] = { 0, 18, 36, 55, 73, 91, 109, 128 };
		const uint32_t highlight[] = { 128, 146, 164, 182, 200, 219, 237, 255 };
		for (uint32_t level = 0; level < 8; level++)
		{
			CAPTURE(level);
			const uint16_t gray = static_cast<uint16_t>((level << 9) | (level << 5) | (level << 1));
			CHECK(Vdp::ColorToRGBA(gray, Intensity::Normal) == (0xFF000000u | (normal[level] * 0x010101u)));
			CHECK(Vdp::ColorToRGBA(gray, Intensity::Shadow) == (0xFF000000u | (shadow[level] * 0x010101u)));
			CHECK(Vdp::ColorToRGBA(gray, Intensity::Highlight) == (0xFF000000u | (highlight[level] * 0x010101u)));
			// Channels are independent.
			CHECK(Vdp::ColorToRGBA(static_cast<uint16_t>(level << 5)) == (0xFF000000u | (normal[level] << 8)));
		}
	}

	TEST_CASE("An empty screen shows the backdrop colour selected by register 7")
	{
		for (bool h40 : { false, true })
		{
			VdpFixture f(h40);
			f.Reg(7, 0x2A);
			f.RunFrame();
			CHECK(f.Video.GetDisplayWidth() == (h40 ? 320u : 256u));
			CHECK(f.Video.GetDisplayHeight() == 224);
			CheckFrame(f, [](uint32_t, uint32_t) { return Rgba(0x2A); });

			// The top two bits of the register are not part of the colour index.
			f.Reg(7, 0xC5);
			f.RunFrame();
			CheckFrame(f, [](uint32_t, uint32_t) { return Rgba(0x05); });
		}
	}

	TEST_CASE("Lines below the active display are not drawn")
	{
		VdpFixture f;
		f.Reg(7, 0x2A);
		f.RunFrame();
		for (uint32_t y = 224; y < Vdp::MaxHeight; y++)
			CHECK(f.Pixel(0, y) == 0xFF000000u);
	}

	TEST_CASE("A plane A cell is drawn with its tile and palette line")
	{
		VdpFixture f;
		f.CellA(3, 2, 5 | Pal(1));
		f.RunFrame();
		CheckFrame(f, [](uint32_t x, uint32_t y) { return InRect(x, y, 24, 16, 8, 8) ? Rgba(0x15) : Rgba(0x00); });
	}

	TEST_CASE("A plane B cell is drawn with its tile and palette line")
	{
		VdpFixture f;
		f.CellB(39, 27, 9 | Pal(3));
		f.RunFrame();
		CheckFrame(f, [](uint32_t x, uint32_t y) { return InRect(x, y, 312, 216, 8, 8) ? Rgba(0x39) : Rgba(0x00); });
	}

	TEST_CASE("Tile indices use all eleven bits")
	{
		VdpFixture f;
		f.SolidTile(0x555, 7);
		f.SolidTile(0x155, 8);
		f.CellA(0, 0, 0x555);
		f.RunFrame();
		CHECK(f.Pixel(0, 0) == Rgba(0x07));
	}

	TEST_CASE("Plane A and plane B order follows their priority bits")
	{
		// Indexed by (A priority, B priority).
		const bool planeAWins[2][2] = { { true, false }, { true, true } };
		for (uint32_t priorityA = 0; priorityA < 2; priorityA++)
		{
			for (uint32_t priorityB = 0; priorityB < 2; priorityB++)
			{
				CAPTURE(priorityA);
				CAPTURE(priorityB);
				VdpFixture f;
				f.CellA(2, 2, static_cast<uint16_t>(1 | (priorityA ? Priority : 0)));
				f.CellB(2, 2, static_cast<uint16_t>(2 | Pal(1) | (priorityB ? Priority : 0)));
				f.RunFrame();
				const uint32_t expected = planeAWins[priorityA][priorityB] ? Rgba(0x01) : Rgba(0x12);
				CheckFrame(f, [expected](uint32_t x, uint32_t y) { return InRect(x, y, 16, 16, 8, 8) ? expected : Rgba(0x00); });
			}
		}
	}

	TEST_CASE("Sprites, plane A and plane B are layered by priority in all eight combinations")
	{
		enum class Winner { A, B, Sprite };
		struct Case
		{
			bool PriorityA;
			bool PriorityB;
			bool PrioritySprite;
			Winner Expected;
		};
		// Front to back: high sprite, high A, high B, low sprite, low A, low B.
		const Case cases[] =
		{
			{ false, false, false, Winner::Sprite },
			{ false, false, true,  Winner::Sprite },
			{ false, true,  false, Winner::B },
			{ false, true,  true,  Winner::Sprite },
			{ true,  false, false, Winner::A },
			{ true,  false, true,  Winner::Sprite },
			{ true,  true,  false, Winner::A },
			{ true,  true,  true,  Winner::Sprite },
		};

		for (const Case& c : cases)
		{
			CAPTURE(c.PriorityA);
			CAPTURE(c.PriorityB);
			CAPTURE(c.PrioritySprite);
			VdpFixture f;
			f.CellA(2, 2, static_cast<uint16_t>(1 | (c.PriorityA ? Priority : 0)));
			f.CellB(2, 2, static_cast<uint16_t>(2 | Pal(1) | (c.PriorityB ? Priority : 0)));
			f.Sprite(0, 16, 16, 1, 1, 0, static_cast<uint16_t>(3 | Pal(2) | (c.PrioritySprite ? Priority : 0)));
			f.RunFrame();

			uint32_t expected = Rgba(0x23);
			if (c.Expected == Winner::A)
				expected = Rgba(0x01);
			else if (c.Expected == Winner::B)
				expected = Rgba(0x12);
			CheckFrame(f, [expected](uint32_t x, uint32_t y) { return InRect(x, y, 16, 16, 8, 8) ? expected : Rgba(0x00); });
		}
	}

	TEST_CASE("A low priority sprite is in front of low priority plane B but behind high priority plane B")
	{
		for (bool priorityB : { false, true })
		{
			VdpFixture f;
			f.CellB(2, 2, static_cast<uint16_t>(2 | Pal(1) | (priorityB ? Priority : 0)));
			f.Sprite(0, 16, 16, 1, 1, 0, 3 | Pal(2));
			f.RunFrame();
			CHECK(f.Pixel(20, 20) == (priorityB ? Rgba(0x12) : Rgba(0x23)));
		}
	}

	TEST_CASE("Colour 0 is transparent in every layer")
	{
		VdpFixture f;
		LoadHalfTile(f);
		f.Reg(7, 0x30);

		// High priority plane A over low priority plane B: B shows through the transparent half.
		f.CellA(1, 1, HalfTile | Priority);
		f.CellB(1, 1, 2 | Pal(1));
		// Plane B alone: the backdrop shows through.
		f.CellB(3, 1, HalfTile | Pal(1));
		// Sprite over plane A.
		f.CellA(5, 1, 1);
		f.Sprite(0, 40, 8, 1, 1, 1, HalfTile | Pal(2) | Priority);
		// Sprite over nothing.
		f.Sprite(1, 56, 8, 1, 1, 0, HalfTile | Pal(2));
		f.RunFrame();

		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			if (InRect(x, y, 8, 8, 4, 8))
				return Rgba(0x12);
			if (InRect(x, y, 12, 8, 4, 8))
				return Rgba(0x06);
			if (InRect(x, y, 28, 8, 4, 8))
				return Rgba(0x16);
			if (InRect(x, y, 40, 8, 4, 8))
				return Rgba(0x01);
			if (InRect(x, y, 44, 8, 4, 8))
				return Rgba(0x26);
			if (InRect(x, y, 60, 8, 4, 8))
				return Rgba(0x26);
			return Rgba(0x30);
		});
	}

	TEST_CASE("Colour 0 of palette lines 1 to 3 is transparent too, not a drawable colour")
	{
		VdpFixture f;
		f.Reg(7, 0x05);
		f.FillCells(VdpFixture::PlaneABase, 64 * 32, Pal(3));
		f.FillCells(VdpFixture::PlaneBBase, 64 * 32, Pal(2) | Priority);
		f.RunFrame();
		CheckFrame(f, [](uint32_t, uint32_t) { return Rgba(0x05); });
	}

	TEST_CASE("Plane cells flip horizontally and vertically")
	{
		for (const uint16_t flips : c_AllFlips)
		{
			CAPTURE(flips);
			VdpFixture f;
			f.CellA(1, 1, static_cast<uint16_t>(CornerTile | flips));
			f.CellB(4, 2, static_cast<uint16_t>(CornerTile | flips | Pal(1)));
			f.RunFrame();
			CheckCornerTileAt(f, 8, 8, flips, 0);
			CheckCornerTileAt(f, 32, 16, flips, 1);
		}
	}

	TEST_CASE("Register 16 selects the plane size in both directions")
	{
		struct Case
		{
			uint8_t Register;
			uint32_t Columns;
			uint32_t Rows;
		};
		const Case cases[] =
		{
			{ 0x00, 32, 32 }, { 0x01, 64, 32 }, { 0x03, 128, 32 },
			{ 0x10, 32, 64 }, { 0x11, 64, 64 }, { 0x30, 32, 128 },
			// Combinations that would need more than 8 KB are cut down by the chip.
			{ 0x13, 128, 32 }, { 0x33, 128, 32 }, { 0x31, 64, 64 },
		};

		for (const Case& c : cases)
		{
			for (uint32_t plane = 0; plane < 2; plane++)
			{
				CAPTURE(c.Register);
				CAPTURE(plane);
				VdpFixture f;
				f.Reg(16, c.Register);
				const uint32_t base = plane == 0 ? VdpFixture::PlaneABase : VdpFixture::PlaneBBase;
				f.Cell(base, c.Columns, 0, 0, 9);
				f.Cell(base, c.Columns, c.Columns - 1, 0, 8);
				f.Cell(base, c.Columns, c.Columns - 1, c.Rows - 1, 7);

				// Scroll one cell right and one cell down: the last column and row wrap into view.
				f.HScroll(0, 8, 8);
				f.Vsram(plane, static_cast<uint16_t>((c.Rows - 1) * 8));
				f.RunFrame();

				// A plane narrower than the screen repeats across it.
				const uint32_t planeWidth = c.Columns * 8;
				CheckFrame(f, [planeWidth](uint32_t screenX, uint32_t y)
				{
					const uint32_t x = screenX % planeWidth;
					if (InRect(x, y, 0, 0, 8, 8))
						return Rgba(0x07);
					if (InRect(x, y, 0, 8, 8, 8))
						return Rgba(0x08);
					if (InRect(x, y, 8, 8, 8, 8))
						return Rgba(0x09);
					return Rgba(0x00);
				});
			}
		}
	}

	TEST_CASE("Planes repeat when the screen is wider than the plane")
	{
		VdpFixture f;
		f.Reg(16, 0x00);     // 32 x 32 cells = 256 pixels, narrower than the 320 pixel screen
		f.Cell(VdpFixture::PlaneABase, 32, 1, 0, 4);
		f.RunFrame();
		CHECK(f.Pixel(8, 0) == Rgba(0x04));
		CHECK(f.Pixel(256 + 8, 0) == Rgba(0x04));
		CHECK(f.Pixel(256, 0) == Rgba(0x00));
	}

	TEST_CASE("The invalid plane width setting shows row 0 on every row")
	{
		VdpFixture f;
		f.Reg(16, 0x02);
		f.Cell(VdpFixture::PlaneABase, 32, 5, 0, 4);
		f.Cell(VdpFixture::PlaneABase, 32, 6, 1, 3);
		f.RunFrame();
		CheckFrame(f, [](uint32_t x, uint32_t) { return (x >= 40 && x < 48) || (x >= 296 && x < 304) ? Rgba(0x04) : Rgba(0x00); });
	}

	TEST_CASE("Full-screen horizontal scroll moves each plane by its own table entry")
	{
		VdpFixture f;
		for (uint32_t row = 0; row < 28; row++)
		{
			f.CellA(0, row, 1);
			f.CellB(10, row, 2 | Pal(1));
		}
		f.HScroll(0, 4, 6);
		// Other table entries are not used in this mode.
		f.HScroll(1, 100, 100);
		f.HScroll(8, 100, 100);
		f.RunFrame();
		CheckFrame(f, [](uint32_t x, uint32_t)
		{
			if (x >= 4 && x < 12)
				return Rgba(0x01);
			if (x >= 86 && x < 94)
				return Rgba(0x12);
			return Rgba(0x00);
		});
	}

	TEST_CASE("Horizontal scroll values are 10 bits and negative values scroll left")
	{
		VdpFixture f;
		f.CellA(0, 0, 1);
		f.CellA(1, 0, 3);
		f.CellA(63, 0, 4);
		f.HScroll(0, 0x03FF, 0);
		f.RunFrame();
		CHECK(f.Pixel(0, 0) == Rgba(0x01));
		CHECK(f.Pixel(6, 0) == Rgba(0x01));
		CHECK(f.Pixel(7, 0) == Rgba(0x03));
		CHECK(f.Pixel(14, 0) == Rgba(0x03));
		CHECK(f.Pixel(15, 0) == Rgba(0x00));

		// The upper six bits are ignored, and scrolling right wraps the last column in.
		f.HScroll(0, 0xFC08, 0);
		f.RunFrame();
		CHECK(f.Pixel(0, 0) == Rgba(0x04));
		CHECK(f.Pixel(7, 0) == Rgba(0x04));
		CHECK(f.Pixel(8, 0) == Rgba(0x01));
		CHECK(f.Pixel(16, 0) == Rgba(0x03));
	}

	TEST_CASE("All ten horizontal scroll bits are used on a 128-cell plane")
	{
		for (const uint16_t scroll : { uint16_t{ 0x0200 }, uint16_t{ 0xFE00 } })
		{
			CAPTURE(scroll);
			VdpFixture f;
			f.Reg(16, 0x03);
			f.Cell(VdpFixture::PlaneABase, 128, 64, 0, 4);
			f.Cell(VdpFixture::PlaneBBase, 128, 65, 0, 5 | Pal(1));
			f.HScroll(0, scroll, scroll);
			f.RunFrame();
			// Scrolled right by 512 pixels: plane column 64 is at the left edge.
			CheckFrame(f, [](uint32_t x, uint32_t y)
			{
				if (InRect(x, y, 0, 0, 8, 8))
					return Rgba(0x04);
				if (InRect(x, y, 8, 0, 8, 8))
					return Rgba(0x15);
				return Rgba(0x00);
			});
		}
	}

	TEST_CASE("Per-cell horizontal scroll uses the table entry of each strip's first line")
	{
		VdpFixture f;
		f.Reg(11, 0x02);
		for (uint32_t row = 0; row < 28; row++)
		{
			f.CellA(0, row, 1);
			f.CellB(10, row, 2 | Pal(1));
		}
		for (uint32_t line = 0; line < 224; line++)
			f.HScroll(line, 200, 200);      // entries inside a strip must be ignored
		f.HScroll(0, 0, 0);
		f.HScroll(8, 16, 24);
		f.HScroll(16, 3, 5);
		for (uint32_t line = 24; line < 224; line += 8)
			f.HScroll(line, 0, 0);
		f.RunFrame();

		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			uint32_t scrollA = 0;
			uint32_t scrollB = 0;
			if (y >= 8 && y < 16)
			{
				scrollA = 16;
				scrollB = 24;
			}
			else if (y >= 16 && y < 24)
			{
				scrollA = 3;
				scrollB = 5;
			}
			if (x >= scrollA && x < scrollA + 8)
				return Rgba(0x01);
			if (x >= 80 + scrollB && x < 88 + scrollB)
				return Rgba(0x12);
			return Rgba(0x00);
		});
	}

	TEST_CASE("Per-line horizontal scroll uses one table entry per line")
	{
		VdpFixture f;
		f.Reg(11, 0x03);
		for (uint32_t row = 0; row < 28; row++)
		{
			f.CellA(0, row, 1);
			f.CellB(10, row, 2 | Pal(1));
		}
		for (uint32_t line = 0; line < 224; line++)
			f.HScroll(line, static_cast<uint16_t>(line % 50), static_cast<uint16_t>((line * 3) % 70));
		f.RunFrame();

		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			const uint32_t scrollA = y % 50;
			const uint32_t scrollB = (y * 3) % 70;
			if (x >= scrollA && x < scrollA + 8)
				return Rgba(0x01);
			if (x >= 80 + scrollB && x < 88 + scrollB)
				return Rgba(0x12);
			return Rgba(0x00);
		});
	}

	TEST_CASE("The undocumented horizontal scroll mode 1 only uses the first eight table entries")
	{
		VdpFixture f;
		f.Reg(11, 0x01);
		for (uint32_t row = 0; row < 28; row++)
			f.CellA(0, row, 1);
		for (uint32_t line = 0; line < 224; line++)
			f.HScroll(line, 200, 0);
		for (uint32_t line = 0; line < 8; line++)
			f.HScroll(line, static_cast<uint16_t>(line * 2), 0);
		f.RunFrame();
		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			const uint32_t scroll = (y & 7) * 2;
			return x >= scroll && x < scroll + 8 ? Rgba(0x01) : Rgba(0x00);
		});
	}

	TEST_CASE("Full-screen vertical scroll moves each plane by its own VSRAM entry")
	{
		VdpFixture f;
		f.FillCells(VdpFixture::PlaneABase + 0 * 128, 64, 1);
		f.FillCells(VdpFixture::PlaneABase + 1 * 128, 64, 2);
		f.FillCells(VdpFixture::PlaneBBase + 4 * 128, 64, 3 | Pal(1));
		f.Vsram(0, 4);
		f.Vsram(1, 9);
		// Entries of other columns are not used in this mode.
		for (uint32_t i = 2; i < 40; i++)
			f.Vsram(i, 100);
		f.RunFrame();

		CheckFrame(f, [](uint32_t, uint32_t y)
		{
			if (y < 4)
				return Rgba(0x01);
			if (y < 12)
				return Rgba(0x02);
			// Plane B row 4 (lines 32-39) moved up by 9.
			if (y >= 23 && y < 31)
				return Rgba(0x13);
			return Rgba(0x00);
		});
	}

	TEST_CASE("Vertical scroll wraps at the plane height")
	{
		VdpFixture f;
		f.FillCells(VdpFixture::PlaneABase + 31 * 128, 64, 1);
		f.Vsram(0, 0x3F8);     // -8 in 10 bits; the plane is 256 lines tall
		f.RunFrame();
		CheckFrame(f, [](uint32_t, uint32_t y) { return y < 8 ? Rgba(0x01) : Rgba(0x00); });
	}

	TEST_CASE("Two-cell vertical scroll gives every 16-pixel column its own VSRAM entry")
	{
		VdpFixture f;
		f.Reg(11, 0x04);
		f.FillCells(VdpFixture::PlaneABase + 0 * 128, 64, 1);
		f.FillCells(VdpFixture::PlaneABase + 1 * 128, 64, 2);
		f.FillCells(VdpFixture::PlaneBBase + 10 * 128, 64, 3 | Pal(1));
		f.FillCells(VdpFixture::PlaneBBase + 11 * 128, 64, 4 | Pal(1));
		for (uint32_t column = 0; column < 20; column++)
		{
			f.Vsram(column * 2, static_cast<uint16_t>(column % 5));
			f.Vsram(column * 2 + 1, static_cast<uint16_t>((column * 3) % 7));
		}
		f.RunFrame();

		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			const uint32_t column = x / 16;
			const uint32_t lineA = y + column % 5;
			const uint32_t lineB = y + (column * 3) % 7;
			if (lineA < 8)
				return Rgba(0x01);
			if (lineA < 16)
				return Rgba(0x02);
			if (lineB >= 80 && lineB < 88)
				return Rgba(0x13);
			if (lineB >= 88 && lineB < 96)
				return Rgba(0x14);
			return Rgba(0x00);
		});
	}

	TEST_CASE("Two-cell vertical scroll columns move with the fine horizontal scroll")
	{
		VdpFixture f;
		f.Reg(11, 0x04);
		f.FillCells(VdpFixture::PlaneABase + 0 * 128, 64, 1);
		f.FillCells(VdpFixture::PlaneABase + 1 * 128, 64, 2);
		f.HScroll(0, 4, 0);
		f.Vsram(2, 8);       // column 1 of plane A
		f.RunFrame();
		// Column 1 now covers x = 20..35.
		CHECK(f.Pixel(19, 0) == Rgba(0x01));
		CHECK(f.Pixel(20, 0) == Rgba(0x02));
		CHECK(f.Pixel(35, 0) == Rgba(0x02));
		CHECK(f.Pixel(36, 0) == Rgba(0x01));
		CHECK(f.Pixel(20, 8) == Rgba(0x00));
		CHECK(f.Pixel(19, 8) == Rgba(0x02));
	}

	TEST_CASE("The partial left column in two-cell scroll uses the last two VSRAM entries ANDed in H40")
	{
		VdpFixture f(true);
		f.Reg(11, 0x04);
		f.FillCells(VdpFixture::PlaneABase + 0 * 128, 64, 1);
		f.FillCells(VdpFixture::PlaneABase + 1 * 128, 64, 2);
		f.HScroll(0, 4, 0);
		f.Vsram(38, 8);
		f.Vsram(39, 8 | 16);
		f.RunFrame();
		// x = 0..3 is the partial column: scrolled by 8 & 24 = 8, so it shows row 1.
		CHECK(f.Pixel(0, 0) == Rgba(0x02));
		CHECK(f.Pixel(3, 0) == Rgba(0x02));
		CHECK(f.Pixel(4, 0) == Rgba(0x01));
		CHECK(f.Pixel(0, 8) == Rgba(0x00));
		CHECK(f.Pixel(4, 8) == Rgba(0x02));
	}

	TEST_CASE("The partial left column in two-cell scroll is unscrolled in H32")
	{
		VdpFixture f(false);
		f.Reg(11, 0x04);
		f.FillCells(VdpFixture::PlaneABase + 0 * 128, 64, 1);
		f.FillCells(VdpFixture::PlaneABase + 1 * 128, 64, 2);
		f.HScroll(0, 4, 0);
		f.Vsram(0, 8);
		f.Vsram(38, 8);
		f.Vsram(39, 8);
		f.RunFrame();
		CHECK(f.Pixel(0, 0) == Rgba(0x01));
		CHECK(f.Pixel(3, 0) == Rgba(0x01));
		CHECK(f.Pixel(4, 0) == Rgba(0x02));
	}

	TEST_CASE("The window replaces plane A in the area selected by registers 17 and 18")
	{
		struct Case
		{
			uint8_t Register17;
			uint8_t Register18;
			bool (*InWindow)(uint32_t x, uint32_t y);
		};
		const Case cases[] =
		{
			{ 0x00, 0x00, [](uint32_t, uint32_t) { return false; } },
			{ 0x00, 0x02, [](uint32_t, uint32_t y) { return y < 16; } },
			{ 0x00, 0x9A, [](uint32_t, uint32_t y) { return y >= 208; } },
			{ 0x03, 0x00, [](uint32_t x, uint32_t) { return x < 48; } },
			{ 0x8A, 0x00, [](uint32_t x, uint32_t) { return x >= 160; } },
			{ 0x02, 0x02, [](uint32_t x, uint32_t y) { return y < 16 || x < 32; } },
			{ 0x92, 0x94, [](uint32_t x, uint32_t y) { return y >= 160 || x >= 288; } },
			{ 0x02, 0x94, [](uint32_t x, uint32_t y) { return y >= 160 || x < 32; } },
			{ 0x92, 0x02, [](uint32_t x, uint32_t y) { return y < 16 || x >= 288; } },
			{ 0x80, 0x00, [](uint32_t, uint32_t) { return true; } },
			{ 0x00, 0x80, [](uint32_t, uint32_t) { return true; } },
			{ 0x1F, 0x00, [](uint32_t, uint32_t) { return true; } },
			{ 0x9F, 0x00, [](uint32_t, uint32_t) { return false; } },
			{ 0x00, 0x1F, [](uint32_t, uint32_t) { return true; } },
			{ 0x00, 0x9F, [](uint32_t, uint32_t) { return false; } },
		};

		VdpFixture f;
		f.FillCells(VdpFixture::PlaneABase, 64 * 32, 1);
		f.FillCells(VdpFixture::WindowBase, 64 * 32, 3 | Pal(1));
		for (const Case& c : cases)
		{
			CAPTURE(c.Register17);
			CAPTURE(c.Register18);
			f.Reg(17, c.Register17);
			f.Reg(18, c.Register18);
			f.RunFrame();
			CheckFrame(f, [&c](uint32_t x, uint32_t y) { return c.InWindow(x, y) ? Rgba(0x13) : Rgba(0x01); });
		}
	}

	TEST_CASE("The window does not scroll and plane A keeps scrolling beside it")
	{
		VdpFixture f;
		f.FillCells(VdpFixture::PlaneABase, 64 * 32, 1);
		f.FillCells(VdpFixture::WindowBase, 64 * 32, 3 | Pal(1));
		f.CellW(1, 1, 4 | Pal(1));
		f.CellA(10, 0, 6);
		f.Reg(17, 0x03);
		f.HScroll(0, 5, 0);
		f.Vsram(0, 3);
		f.RunFrame();

		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			if (x < 48)
				return InRect(x, y, 8, 8, 8, 8) ? Rgba(0x14) : Rgba(0x13);
			// Plane A cell (10, 0), moved right by 5 and up by 3.
			return InRect(x, y, 85, 0, 8, 5) ? Rgba(0x06) : Rgba(0x01);
		});
	}

	TEST_CASE("Window cells flip and carry priority like plane cells")
	{
		for (const uint16_t flips : c_AllFlips)
		{
			CAPTURE(flips);
			VdpFixture f;
			f.Reg(18, 0x80);
			f.CellW(2, 3, static_cast<uint16_t>(CornerTile | flips | Pal(2)));
			f.RunFrame();
			CheckCornerTileAt(f, 16, 24, flips, 2);
		}

		// A high priority window cell hides a low priority sprite; a low priority one does not.
		for (bool priority : { false, true })
		{
			VdpFixture f;
			f.Reg(18, 0x80);
			f.CellW(2, 2, static_cast<uint16_t>(1 | (priority ? Priority : 0)));
			f.Sprite(0, 16, 16, 1, 1, 0, 3 | Pal(2));
			f.RunFrame();
			CHECK(f.Pixel(20, 20) == (priority ? Rgba(0x01) : Rgba(0x23)));
		}
	}

	TEST_CASE("The window name table is 64 cells wide in H40 and 32 in H32")
	{
		// The same VRAM word is cell (31, 1) of a 32-wide table and cell (63, 0) of a 64-wide one.
		const uint32_t address = VdpFixture::WindowBase + (32 + 31) * 2;

		VdpFixture f32(false);
		f32.Reg(18, 0x80);
		f32.VramWord(address, 4);
		f32.RunFrame();
		CheckFrame(f32, [](uint32_t x, uint32_t y) { return InRect(x, y, 248, 8, 8, 8) ? Rgba(0x04) : Rgba(0x00); });

		VdpFixture f40(true);
		f40.Reg(18, 0x80);
		f40.VramWord(address, 4);
		f40.CellW(39, 1, 5);
		f40.RunFrame();
		CheckFrame(f40, [](uint32_t x, uint32_t y) { return InRect(x, y, 312, 8, 8, 8) ? Rgba(0x05) : Rgba(0x00); });
	}

	TEST_CASE("Bit 1 of the window base register is ignored in H40 only")
	{
		VdpFixture f40(true);
		f40.Reg(18, 0x80);
		f40.Reg(3, (VdpFixture::WindowBase >> 10) | 0x02);
		f40.VramWord(VdpFixture::WindowBase, 4);
		f40.RunFrame();
		CHECK(f40.Pixel(0, 0) == Rgba(0x04));

		VdpFixture f32(false);
		f32.Reg(18, 0x80);
		f32.Reg(3, (VdpFixture::WindowBase >> 10) | 0x02);
		f32.VramWord(VdpFixture::WindowBase, 4);
		f32.VramWord(VdpFixture::WindowBase + 0x800, 5);
		f32.RunFrame();
		CHECK(f32.Pixel(0, 0) == Rgba(0x05));
	}

	TEST_CASE("H32 mode shows 256 pixels of the planes")
	{
		VdpFixture f(false);
		f.CellA(31, 0, 4);
		f.CellA(32, 0, 5);
		f.CellB(0, 27, 6 | Pal(1));
		f.RunFrame();
		CHECK(f.Video.GetDisplayWidth() == 256);
		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			if (InRect(x, y, 248, 0, 8, 8))
				return Rgba(0x04);
			if (InRect(x, y, 0, 216, 8, 8))
				return Rgba(0x16);
			return Rgba(0x00);
		});
	}

	TEST_CASE("V30 mode shows 240 lines")
	{
		VdpFixture f;
		f.Video.SetVideoStandard(VideoStandard::PAL);
		f.Reg(1, 0x4C);
		f.CellA(0, 29, 4);
		f.CellA(39, 28, 5);
		f.RunFrame();
		CHECK(f.Video.GetDisplayHeight() == 240);
		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			if (InRect(x, y, 0, 232, 8, 8))
				return Rgba(0x04);
			if (InRect(x, y, 312, 224, 8, 8))
				return Rgba(0x05);
			return Rgba(0x00);
		});
	}

	TEST_CASE("Sprites of every size are drawn column by column and flip as a whole")
	{
		VdpFixture f;
		for (uint32_t i = 0; i < 16; i++)
			f.SolidTile(0x40 + i, (i % 15) + 1);

		for (uint32_t horizontal = 1; horizontal <= 4; horizontal++)
		{
			for (uint32_t vertical = 1; vertical <= 4; vertical++)
			{
				for (const uint16_t flips : c_AllFlips)
				{
					CAPTURE(horizontal);
					CAPTURE(vertical);
					CAPTURE(flips);
					f.Sprite(0, 40, 30, horizontal, vertical, 0, static_cast<uint16_t>(0x40 | Pal(1) | flips));
					f.RunFrame();
					CheckFrame(f, [=](uint32_t x, uint32_t y)
					{
						if (!InRect(x, y, 40, 30, static_cast<int32_t>(horizontal * 8), static_cast<int32_t>(vertical * 8)))
							return Rgba(0x00);
						uint32_t cellX = (x - 40) / 8;
						uint32_t cellY = (y - 30) / 8;
						if (flips & HFlip)
							cellX = horizontal - 1 - cellX;
						if (flips & VFlip)
							cellY = vertical - 1 - cellY;
						const uint32_t tile = cellX * vertical + cellY;
						return Rgba(0x10 + (tile % 15) + 1);
					});
				}
			}
		}
	}

	TEST_CASE("Sprite flips also mirror the pixels inside each cell")
	{
		for (const uint16_t flips : c_AllFlips)
		{
			CAPTURE(flips);
			VdpFixture f;
			f.Sprite(0, 100, 60, 1, 1, 0, static_cast<uint16_t>(CornerTile | flips | Pal(3)));
			f.RunFrame();
			CheckCornerTileAt(f, 100, 60, flips, 3);
		}
	}

	TEST_CASE("Sprites are clipped at the screen edges")
	{
		VdpFixture f;
		f.Sprite(0, -4, -4, 1, 1, 1, CornerTile);
		f.Sprite(1, 316, 220, 1, 1, 0, CornerTile);
		f.RunFrame();
		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			if (InRect(x, y, 0, 0, 4, 4))
				return x == 3 && y == 3 ? Rgba(0x04) : Rgba(0x05);
			if (InRect(x, y, 316, 220, 4, 4))
				return x == 316 && y == 220 ? Rgba(0x01) : Rgba(0x05);
			return Rgba(0x00);
		});
	}

	TEST_CASE("Sprites are drawn in link order with the first in the list on top")
	{
		VdpFixture f;
		f.Sprite(0, 10, 10, 1, 1, 2, 1);
		f.Sprite(2, 14, 10, 1, 1, 1, 2);
		f.Sprite(1, 18, 10, 1, 1, 0, 3);
		f.Sprite(3, 60, 10, 1, 1, 0, 4);     // not linked from anywhere
		f.RunFrame();
		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			if (y < 10 || y >= 18)
				return Rgba(0x00);
			if (x >= 10 && x < 18)
				return Rgba(0x01);
			if (x >= 18 && x < 22)
				return Rgba(0x02);
			if (x >= 22 && x < 26)
				return Rgba(0x03);
			return Rgba(0x00);
		});

		// Relinked 0 -> 1 -> 2: sprite 1 now covers sprite 2.
		f.Sprite(0, 10, 10, 1, 1, 1, 1);
		f.Sprite(1, 18, 10, 1, 1, 2, 3);
		f.Sprite(2, 14, 10, 1, 1, 0, 2);
		f.RunFrame();
		CHECK(f.Pixel(17, 10) == Rgba(0x01));
		CHECK(f.Pixel(19, 10) == Rgba(0x03));
		CHECK(f.Pixel(25, 10) == Rgba(0x03));
	}

	TEST_CASE("A sprite's priority belongs to the sprite that owns the pixel")
	{
		// A low priority sprite in front of a high priority sprite still hides it, and is itself
		// hidden by a high priority plane.
		VdpFixture f;
		f.CellA(2, 2, 1 | Priority);
		f.Sprite(0, 16, 16, 1, 1, 1, 3 | Pal(2));
		f.Sprite(1, 16, 16, 1, 1, 0, 4 | Pal(2) | Priority);
		f.RunFrame();
		CHECK(f.Pixel(20, 20) == Rgba(0x01));
	}

	TEST_CASE("A sprite link loop ends the list instead of hanging")
	{
		VdpFixture f;
		f.Sprite(0, 10, 10, 1, 1, 1, 1);
		f.Sprite(1, 30, 10, 1, 1, 1, 2);     // links to itself
		f.RunFrame();
		CHECK(f.Pixel(10, 10) == Rgba(0x01));
		CHECK(f.Pixel(30, 10) == Rgba(0x02));
		CHECK(f.Video.GetSprites().size() == 80);
	}

	TEST_CASE("A link beyond the sprite count of the mode ends the list")
	{
		// Sprite 70 exists in H40 (80 sprites) but not in H32 (64 sprites).
		for (bool h40 : { false, true })
		{
			VdpFixture f(h40);
			f.Sprite(0, 10, 10, 1, 1, 70, 1);
			f.Sprite(70, 30, 10, 1, 1, 0, 2);
			f.RunFrame();
			CHECK(f.Pixel(10, 10) == Rgba(0x01));
			CHECK(f.Pixel(30, 10) == (h40 ? Rgba(0x02) : Rgba(0x00)));
		}
	}

	TEST_CASE("At most 20 sprites are drawn on a line in H40 and 16 in H32")
	{
		for (bool h40 : { false, true })
		{
			const uint32_t limit = h40 ? 20 : 16;
			for (uint32_t count : { limit, limit + 1 })
			{
				CAPTURE(h40);
				CAPTURE(count);
				VdpFixture f(h40);
				for (uint32_t i = 0; i < count; i++)
					f.Sprite(i, static_cast<int32_t>(i * 10), 50, 1, 1, i + 1 < count ? i + 1 : 0, static_cast<uint16_t>((i % 15) + 1));
				(void)f.Video.ReadStatus();
				f.RunFrame();

				CheckFrame(f, [limit, count](uint32_t x, uint32_t y)
				{
					const uint32_t sprite = x / 10;
					if (y >= 50 && y < 58 && x % 10 < 8 && sprite < count && sprite < limit)
						return Rgba((sprite % 15) + 1);
					return Rgba(0x00);
				});

				const uint16_t status = f.Video.ReadStatus();
				CHECK(((status & c_StatusSpriteOverflow) != 0) == (count > limit));
				// Reading the status register clears the flag.
				CHECK((f.Video.ReadStatus() & c_StatusSpriteOverflow) == 0);
			}
		}
	}

	TEST_CASE("Sprites stop after 320 sprite pixels on a line in H40 and 256 in H32")
	{
		for (bool h40 : { false, true })
		{
			CAPTURE(h40);
			const uint32_t fullSprites = h40 ? 10 : 8;
			VdpFixture f(h40);
			// All but the last two are off screen to the left; they still use up the budget.
			for (uint32_t i = 0; i + 1 < fullSprites; i++)
				f.Sprite(i, -64, 50, 4, 1, i + 1, 1);
			f.Sprite(fullSprites - 1, 100, 50, 4, 1, fullSprites, 2);
			f.Sprite(fullSprites, 200, 50, 4, 1, 0, 3);
			(void)f.Video.ReadStatus();
			f.RunFrame();

			// A 4-cell sprite starting at tile 2 shows tiles 2, 3, 4 and 5.
			CheckFrame(f, [](uint32_t x, uint32_t y) { return InRect(x, y, 100, 50, 32, 8) ? Rgba(0x02 + (x - 100) / 8) : Rgba(0x00); });
			// Running out of pixels is not the "too many sprites" condition.
			CHECK((f.Video.ReadStatus() & c_StatusSpriteOverflow) == 0);
		}
	}

	TEST_CASE("The sprite that crosses the pixel limit is cut off at the limit")
	{
		VdpFixture f;
		f.Sprite(0, -64, 50, 3, 1, 1, 1);                 // 24 pixels
		for (uint32_t i = 1; i <= 9; i++)
			f.Sprite(i, -64, 50, 4, 1, i + 1, 1);         // 9 * 32 = 288, total 312
		f.Sprite(10, 200, 50, 4, 1, 0, 3);                // only 8 pixels left
		f.RunFrame();
		CheckFrame(f, [](uint32_t x, uint32_t y) { return InRect(x, y, 200, 50, 8, 8) ? Rgba(0x03) : Rgba(0x00); });
	}

	TEST_CASE("A sprite at x = 0 hides the sprites after it on the lines it covers")
	{
		VdpFixture f;
		f.Sprite(0, 10, 50, 1, 1, 1, 1);
		f.Sprite(1, -128, 50, 1, 1, 2, 4);     // table x = 0, lines 50-57
		f.Sprite(2, 40, 50, 1, 2, 0, 2);       // lines 50-65
		f.RunFrame();
		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			if (InRect(x, y, 10, 50, 8, 8))
				return Rgba(0x01);
			// The lower cell of sprite 2 (its second tile), below the masking sprite's lines.
			if (InRect(x, y, 40, 58, 8, 8))
				return Rgba(0x03);
			return Rgba(0x00);
		});
	}

	TEST_CASE("A sprite at x = 0 that is first on its line hides nothing")
	{
		VdpFixture f;
		f.Sprite(0, -128, 50, 1, 1, 1, 4);
		f.Sprite(1, 40, 50, 1, 1, 0, 2);
		f.RunFrame();
		CheckFrame(f, [](uint32_t x, uint32_t y) { return InRect(x, y, 40, 50, 8, 8) ? Rgba(0x02) : Rgba(0x00); });
	}

	TEST_CASE("A first-on-line sprite at x = 0 does hide the rest after a line that ran out of sprite pixels")
	{
		VdpFixture f;
		f.Sprite(0, -128, 108, 1, 1, 1, 4);               // the mask, lines 108-115
		f.Sprite(1, 40, 108, 1, 1, 2, 2);                 // the sprite it can hide
		for (uint32_t i = 2; i <= 12; i++)                // 11 * 32 pixels on lines 100-107
			f.Sprite(i, -64, 100, 4, 1, i < 12 ? i + 1 : 0, 1);
		f.RunFrame();
		// Line 108 follows an overflowing line, so the mask works there; from line 109 it does not.
		CheckFrame(f, [](uint32_t x, uint32_t y) { return InRect(x, y, 40, 109, 8, 7) ? Rgba(0x02) : Rgba(0x00); });
	}

	TEST_CASE("Overlapping opaque sprite pixels set the collision flag until the status is read")
	{
		VdpFixture f;
		LoadHalfTile(f);

		// Apart: no collision.
		f.Sprite(0, 10, 10, 1, 1, 1, 1);
		f.Sprite(1, 30, 10, 1, 1, 0, 2);
		f.RunFrame();
		CHECK((f.Video.ReadStatus() & c_StatusSpriteCollision) == 0);

		// Overlapping: collision, cleared by the read.
		f.Sprite(1, 14, 14, 1, 1, 0, 2);
		f.RunFrame();
		CHECK((f.Video.ReadStatus() & c_StatusSpriteCollision) != 0);
		CHECK((f.Video.ReadStatus() & c_StatusSpriteCollision) == 0);

		// Overlapping only where one of them is transparent: no collision.
		f.Sprite(0, 10, 10, 1, 1, 1, HalfTile);          // opaque at x = 14..17
		f.Sprite(1, 6, 10, 1, 1, 0, 2);                  // opaque at x = 6..13
		f.RunFrame();
		CHECK((f.Video.ReadStatus() & c_StatusSpriteCollision) == 0);

		f.Sprite(1, 7, 10, 1, 1, 0, 2);                  // now reaches x = 14
		f.RunFrame();
		CHECK((f.Video.ReadStatus() & c_StatusSpriteCollision) != 0);
	}

	TEST_CASE("Bit 0 of the sprite table base register is ignored in H40 only")
	{
		VdpFixture f40(true);
		f40.Reg(5, (VdpFixture::SpriteBase >> 9) | 0x01);
		f40.Sprite(0, 10, 10, 1, 1, 0, 1);
		f40.RunFrame();
		CHECK(f40.Pixel(10, 10) == Rgba(0x01));

		VdpFixture f32(false);
		f32.Reg(5, (VdpFixture::SpriteBase >> 9) | 0x01);
		f32.Sprite(0, 10, 10, 1, 1, 0, 1);               // written at the even base: not the table now
		f32.VramWords(VdpFixture::SpriteBase + 0x200, { 128 + 20, 0x0000, 2, 128 + 20 });
		f32.RunFrame();
		CHECK(f32.Pixel(10, 10) == Rgba(0x00));
		CHECK(f32.Pixel(20, 20) == Rgba(0x02));
	}

	TEST_CASE("Shadow / highlight mode applies the documented intensity rules")
	{
		constexpr uint16_t none = 0xFFFF;
		struct Case
		{
			const char* Name;
			uint16_t CellA;
			uint16_t CellB;
			uint16_t Sprite;
			uint32_t ExpectedIndex;
			Intensity ExpectedIntensity;
		};
		constexpr uint16_t a = 1;                           // plane A, colour index 0x01
		constexpr uint16_t b = 2 | 0x2000;                  // plane B, colour index 0x12
		constexpr uint16_t sprite = 3 | 0x4000;             // ordinary sprite colour, index 0x23
		constexpr uint16_t highlight = 14 | 0x6000;         // palette 3 colour 14
		constexpr uint16_t shadow = 15 | 0x6000;            // palette 3 colour 15
		constexpr uint32_t backdrop = 0x20;

		const Case cases[] =
		{
			{ "low planes are shadowed", a, b, none, 0x01, Intensity::Shadow },
			{ "high priority plane A is normal", a | Priority, b, none, 0x01, Intensity::Normal },
			{ "high priority plane B is normal", a, b | Priority, none, 0x12, Intensity::Normal },
			{ "low plane B alone is shadowed", 0, b, none, 0x12, Intensity::Shadow },
			{ "the backdrop is shadowed", 0, 0, none, backdrop, Intensity::Shadow },
			{ "a transparent high priority A cell lifts the shadow from B", Priority, b, none, 0x12, Intensity::Normal },
			{ "a transparent high priority B cell lifts the shadow from A", a, Priority, none, 0x01, Intensity::Normal },
			{ "a transparent high priority cell lifts the shadow from the backdrop", Priority, 0, none, backdrop, Intensity::Normal },
			{ "a low priority sprite over low planes is shadowed", a, b, sprite, 0x23, Intensity::Shadow },
			{ "a high priority sprite is normal", a, b, sprite | Priority, 0x23, Intensity::Normal },
			{ "a low priority sprite over a transparent high priority cell is normal", Priority, b, sprite, 0x23, Intensity::Normal },
			{ "a low priority sprite behind a high priority plane is hidden", a | Priority, b, sprite, 0x01, Intensity::Normal },
			{ "sprite colour 14 of palette 0 is never shadowed", a, b, 14, 0x0E, Intensity::Normal },
			{ "sprite colour 14 of palette 2 is never shadowed", a, b, 14 | 0x4000, 0x2E, Intensity::Normal },
			{ "sprite colour 15 of palette 0 is an ordinary colour", a, b, 15, 0x0F, Intensity::Shadow },
			{ "palette 3 colours other than 14 and 15 are ordinary", a, b, 3 | 0x6000, 0x33, Intensity::Shadow },
			{ "the highlight operator makes a shadowed pixel normal", a, b, highlight, 0x01, Intensity::Normal },
			{ "a high priority highlight operator does the same", a, b, highlight | Priority, 0x01, Intensity::Normal },
			{ "the highlight operator highlights a normal pixel", a | Priority, b, highlight | Priority, 0x01, Intensity::Highlight },
			{ "the highlight operator works on plane B", 0, b | Priority, highlight | Priority, 0x12, Intensity::Highlight },
			{ "the highlight operator works on the backdrop", 0, 0, highlight, backdrop, Intensity::Normal },
			{ "the shadow operator keeps a shadowed pixel shadowed", a, b, shadow, 0x01, Intensity::Shadow },
			{ "the shadow operator shadows a normal pixel", a | Priority, b, shadow | Priority, 0x01, Intensity::Shadow },
			{ "a low priority operator behind a high priority plane does nothing", a | Priority, b, highlight, 0x01, Intensity::Normal },
			{ "a low priority shadow operator behind a high priority plane does nothing", a | Priority, b, shadow, 0x01, Intensity::Normal },
			{ "a low priority operator over a transparent high priority cell highlights what shows", Priority, b, highlight, 0x12, Intensity::Highlight },
		};

		for (const Case& c : cases)
		{
			CAPTURE(c.Name);
			VdpFixture f;
			f.Reg(12, 0x89);
			f.Reg(7, backdrop);
			f.CellA(2, 2, c.CellA);
			f.CellB(2, 2, c.CellB);
			if (c.Sprite != none)
				f.Sprite(0, 16, 16, 1, 1, 0, c.Sprite);
			f.RunFrame();

			const uint32_t expected = Rgba(c.ExpectedIndex, c.ExpectedIntensity);
			CheckFrame(f, [expected](uint32_t x, uint32_t y)
			{
				return InRect(x, y, 16, 16, 8, 8) ? expected : Rgba(backdrop, Intensity::Shadow);
			});
		}
	}

	TEST_CASE("Without shadow / highlight mode the operator colours are ordinary sprite colours")
	{
		VdpFixture f;
		f.Sprite(0, 16, 16, 1, 1, 1, 14 | Pal(3));
		f.Sprite(1, 32, 16, 1, 1, 0, 15 | Pal(3));
		f.CellA(2, 2, 1);
		f.RunFrame();
		CHECK(f.Pixel(16, 16) == Rgba(0x3E));
		CHECK(f.Pixel(32, 16) == Rgba(0x3F));
		CHECK(f.Pixel(100, 100) == Rgba(0x00));
	}

	TEST_CASE("With the display disabled the whole picture is the backdrop colour")
	{
		VdpFixture f;
		f.Reg(7, 0x15);
		f.FillCells(VdpFixture::PlaneABase, 64 * 32, 1);
		f.Sprite(0, 16, 16, 1, 1, 0, 3 | Priority);
		f.Reg(1, 0x04);
		f.RunFrame();
		CheckFrame(f, [](uint32_t, uint32_t) { return Rgba(0x15); });

		f.Reg(1, 0x44);
		f.RunFrame();
		CHECK(f.Pixel(0, 0) == Rgba(0x01));
	}

	TEST_CASE("Mode 4 is not rendered: the picture is the backdrop colour")
	{
		VdpFixture f;
		f.Reg(7, 0x15);
		f.FillCells(VdpFixture::PlaneABase, 64 * 32, 1);
		f.Reg(1, 0x40);
		f.RunFrame();
		CheckFrame(f, [](uint32_t, uint32_t) { return Rgba(0x15); });
	}

	TEST_CASE("Register 0 bit 5 blanks the leftmost eight pixels to the backdrop colour")
	{
		VdpFixture f;
		f.Reg(7, 0x15);
		f.Reg(0, 0x24);
		f.FillCells(VdpFixture::PlaneABase, 64 * 32, 1);
		f.Sprite(0, 4, 16, 1, 1, 0, 3 | Priority);
		f.RunFrame();
		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			if (x < 8)
				return Rgba(0x15);
			return InRect(x, y, 8, 16, 4, 8) ? Rgba(0x03) : Rgba(0x01);
		});
	}

	TEST_CASE("Changes made from a horizontal interrupt affect only the lines after it")
	{
		VdpFixture f;
		f.Reg(0, 0x14);
		f.Reg(10, 99);
		f.Reg(7, 0x20);
		for (uint32_t row = 0; row < 28; row++)
			f.CellA(0, row, 1);

		uint32_t interrupts = 0;
		do
		{
			f.Video.BeginLine();
			f.Video.EnterHBlank();
			if (f.Video.GetInterruptLevel() == 4)
			{
				// What a raster-effect handler does: new palette entry, scroll and backdrop.
				f.Video.AcknowledgeInterrupt(4);
				interrupts++;
				if (f.Video.GetLine() == 99)
				{
					f.Cram(1, 0x0E0E);
					f.HScroll(0, 16, 0);
					f.Reg(7, 0x21);
				}
			}
			f.Video.EndLine();
		} while (f.Video.GetLine() != 0);

		CHECK(interrupts == 2);     // lines 99 and 199
		CheckFrame(f, [](uint32_t x, uint32_t y)
		{
			if (y < 100)
				return x < 8 ? Rgba(0x01) : Rgba(0x20);
			return x >= 16 && x < 24 ? Vdp::ColorToRGBA(0x0E0E) : Rgba(0x21);
		});
	}

	TEST_CASE("A palette entry rewritten before every line gives a per-line gradient")
	{
		VdpFixture f;
		const auto lineColor = [](uint32_t line)
		{
			return static_cast<uint16_t>(((line & 7) << 1) | (((line >> 3) & 7) << 5) | (((line >> 6) & 7) << 9));
		};

		do
		{
			f.Cram(0, lineColor(f.Video.GetLine()));
			f.RunLine();
		} while (f.Video.GetLine() != 0);

		CheckFrame(f, [&](uint32_t, uint32_t y) { return Vdp::ColorToRGBA(lineColor(y)); });
	}

	TEST_CASE("Vertical scroll, display enable and screen width can change between lines")
	{
		VdpFixture f;
		f.Reg(7, 0x20);
		f.FillCells(VdpFixture::PlaneABase + 0 * 128, 64, 1);
		f.FillCells(VdpFixture::PlaneABase + 1 * 128, 64, 2);

		do
		{
			const uint32_t line = f.Video.GetLine();
			if (line == 4)
				f.Vsram(0, 4);          // lines 4.. show plane line 8.. (row 1)
			if (line == 6)
				f.Reg(1, 0x04);         // display off for lines 6-7
			if (line == 8)
			{
				f.Reg(1, 0x44);
				f.Vsram(0, 0x3F8);      // line 8 shows plane line 0 again
			}
			f.RunLine();
		} while (f.Video.GetLine() != 0);

		CheckFrame(f, [](uint32_t, uint32_t y)
		{
			if (y < 4)
				return Rgba(0x01);
			if (y < 6)
				return Rgba(0x02);
			if (y < 8)
				return Rgba(0x20);
			if (y < 16)
				return Rgba(0x01);
			if (y < 24)
				return Rgba(0x02);
			return Rgba(0x20);
		});
	}

	TEST_CASE("Debug layer toggles hide exactly one layer each")
	{
		VdpFixture f;
		f.Reg(7, 0x20);
		f.Reg(17, 0x02);     // window over x < 32
		f.FillCells(VdpFixture::PlaneABase, 64 * 32, 1);
		f.FillCells(VdpFixture::PlaneBBase, 64 * 32, 2 | Pal(1));
		f.FillCells(VdpFixture::WindowBase, 64 * 32, 3 | Pal(2));
		f.Sprite(0, 100, 100, 1, 1, 0, 4 | Pal(3));

		const auto check = [&f](uint32_t windowColor, uint32_t planeColor, uint32_t spriteColor)
		{
			f.RunFrame();
			CheckFrame(f, [=](uint32_t x, uint32_t y)
			{
				if (InRect(x, y, 100, 100, 8, 8))
					return Rgba(spriteColor);
				return x < 32 ? Rgba(windowColor) : Rgba(planeColor);
			});
		};

		check(0x23, 0x01, 0x34);

		f.Video.SetLayerEnabled(Vdp::Layer::Sprites, false);
		CHECK(!f.Video.IsLayerEnabled(Vdp::Layer::Sprites));
		check(0x23, 0x01, 0x01);
		f.Video.SetLayerEnabled(Vdp::Layer::Sprites, true);

		f.Video.SetLayerEnabled(Vdp::Layer::PlaneA, false);
		check(0x23, 0x12, 0x34);
		f.Video.SetLayerEnabled(Vdp::Layer::PlaneA, true);

		f.Video.SetLayerEnabled(Vdp::Layer::Window, false);
		check(0x12, 0x01, 0x34);
		f.Video.SetLayerEnabled(Vdp::Layer::Window, true);

		f.Video.SetLayerEnabled(Vdp::Layer::PlaneB, false);
		f.Video.SetLayerEnabled(Vdp::Layer::PlaneA, false);
		f.Video.SetLayerEnabled(Vdp::Layer::Window, false);
		check(0x20, 0x20, 0x34);

		f.Video.SetLayerEnabled(Vdp::Layer::PlaneB, true);
		f.Video.SetLayerEnabled(Vdp::Layer::PlaneA, true);
		f.Video.SetLayerEnabled(Vdp::Layer::Window, true);
		CHECK(f.Video.IsLayerEnabled(Vdp::Layer::PlaneA));
		check(0x23, 0x01, 0x34);
	}

	TEST_CASE("Interlace mode 2 uses 8x16 cells and shows alternate lines in each field")
	{
		VdpFixture f;
		f.Reg(12, 0x87);
		// Cell 0 now spans the first 64 bytes, so the fixture's 8x8 tile 1 has to go for cell 0 to be empty.
		f.SolidTile(1, 0);
		// Cell 1 occupies 64 bytes at $40: sixteen rows, row r in colour (r % 15) + 1.
		f.SetVramWrite(0x40);
		for (uint32_t row = 0; row < 16; row++)
		{
			const uint16_t word = static_cast<uint16_t>(((row % 15) + 1) * 0x1111);
			f.Video.WriteData(word);
			f.Video.WriteData(word);
		}
		f.CellA(0, 0, 1);
		f.CellA(2, 0, 1 | VFlip);
		// A sprite at interlaced y = 40: screen lines 20-27.
		f.VramWords(VdpFixture::SpriteBase, { 256 + 40, 0x0000, 1 | Pal(1), 128 + 100 });

		for (uint32_t field = 0; field < 2; field++)
		{
			CAPTURE(field);
			REQUIRE(f.Video.IsOddFrame() == (field == 1));
			f.RunFrame();
			CheckFrame(f, [field](uint32_t x, uint32_t y)
			{
				const uint32_t row = y * 2 + field;
				if (InRect(x, y, 0, 0, 8, 8))
					return Rgba((row % 15) + 1);
				if (InRect(x, y, 16, 0, 8, 8))
					return Rgba(((15 - row) % 15) + 1);
				if (InRect(x, y, 100, 20, 8, 8))
					return Rgba(0x10 + ((row - 40) % 15) + 1);
				return Rgba(0x00);
			});
		}
	}

	TEST_CASE("Two VDPs keep separate state")
	{
		VdpFixture first;
		VdpFixture second;
		first.Reg(7, 0x11);
		second.Reg(7, 0x22);
		first.CellA(0, 0, 3);
		for (uint32_t line = 0; line < 262; line++)
		{
			first.RunLine();
			second.RunLine();
		}
		CHECK(first.Pixel(0, 0) == Rgba(0x03));
		CHECK(first.Pixel(100, 100) == Rgba(0x11));
		CHECK(second.Pixel(0, 0) == Rgba(0x22));
		CHECK(second.Pixel(100, 100) == Rgba(0x22));
	}

	TEST_CASE("Random port traffic and random memory contents never break rendering")
	{
		class NoiseBus : public VdpBus
		{
		public:
			uint16_t ReadDmaWord(uint32_t address) override
			{
				m_State = m_State * 1664525u + 1013904223u + address;
				return static_cast<uint16_t>(m_State >> 12);
			}

		private:
			uint32_t m_State = 12345;
		};

		std::mt19937 random(0x5EED1234u);
		NoiseBus bus;
		Vdp vdp;
		vdp.SetBus(&bus);

		const auto runFrames = [&vdp](uint32_t frames)
		{
			for (uint32_t i = 0; i < frames * vdp.GetLinesPerFrame(); i++)
			{
				vdp.BeginLine();
				vdp.SetLineProgress(1700);
				(void)vdp.ReadHVCounter();
				(void)vdp.ReadStatus();
				vdp.EnterHBlank();
				vdp.EndLine();
			}
		};

		// Phase 1: arbitrary port accesses, including DMA of every kind with arbitrary parameters.
		for (uint32_t i = 0; i < 30000; i++)
		{
			switch (random() % 12)
			{
				case 0:
				case 1:
				case 2:
					vdp.WriteControl(static_cast<uint16_t>(0x8000 | ((random() % 24) << 8) | (random() & 0xFF)));
					break;
				case 3:
				case 4:
					vdp.WriteControl(static_cast<uint16_t>(random()));
					break;
				case 5:
				case 6:
				case 7:
					vdp.WriteData(static_cast<uint16_t>(random()));
					break;
				case 8:
					(void)vdp.ReadData();
					break;
				case 9:
					(void)vdp.ReadStatus();
					vdp.SetLineProgress(random() % 5000);
					(void)vdp.ReadHVCounter();
					break;
				case 10:
					vdp.BeginLine();
					vdp.EnterHBlank();
					vdp.EndLine();
					break;
				default:
					vdp.AcknowledgeInterrupt(static_cast<uint8_t>(random() % 8));
					(void)vdp.GetInterruptLevel();
					if (random() % 64 == 0)
						vdp.SetVideoStandard((random() & 1) ? VideoStandard::PAL : VideoStandard::NTSC);
					break;
			}
			REQUIRE(vdp.GetLine() < vdp.GetLinesPerFrame());
		}
		runFrames(2);

		// Phase 2: completely random memories and registers with the display forced on, in every
		// screen mode. This is where a renderer indexing error would show up under the sanitizers.
		for (uint32_t scene = 0; scene < 48; scene++)
		{
			for (uint32_t address = 0; address < 0x10000; address += 2)
				vdp.WriteVRAM16(address, static_cast<uint16_t>(random()));
			for (uint32_t index = 0; index < 64; index++)
				vdp.WriteCRAM(index, static_cast<uint16_t>(random()));
			for (uint32_t index = 0; index < 40; index++)
				vdp.WriteVSRAM(index, static_cast<uint16_t>(random()));
			for (uint32_t index = 0; index < 24; index++)
				vdp.SetRegister(index, static_cast<uint8_t>(random()));
			vdp.SetRegister(1, static_cast<uint8_t>((random() & 0xAB) | 0x44));
			// Cycle through H32/H40, shadow/highlight and the interlace settings.
			vdp.SetRegister(12, static_cast<uint8_t>((scene & 1) | ((scene & 2) << 2) | (((scene >> 2) & 3) << 1)));
			vdp.SetVideoStandard((scene / 16) % 2 ? VideoStandard::PAL : VideoStandard::NTSC);
			runFrames(2);

			std::vector<uint32_t> image;
			uint32_t width = 0;
			uint32_t height = 0;
			vdp.RenderPlane(Vdp::Plane::A, image, width, height);
			vdp.RenderPlane(Vdp::Plane::B, image, width, height);
			vdp.RenderPlane(Vdp::Plane::Window, image, width, height);
			vdp.RenderTiles(random() % 8, random() % 4096, random() % 4096, random() % 80, image, width, height);
			CHECK(vdp.GetSprites().size() <= 80);

			std::vector<uint8_t> state;
			vdp.Serialize(state);
			CHECK(vdp.Deserialize(state));
		}

		// Every pixel that was drawn is opaque.
		const uint32_t* frame = vdp.GetFramebuffer();
		uint32_t transparent = 0;
		for (uint32_t i = 0; i < Vdp::MaxWidth * Vdp::MaxHeight; i++)
			transparent += (frame[i] >> 24) != 0xFF ? 1 : 0;
		CHECK(transparent == 0);
	}
}
