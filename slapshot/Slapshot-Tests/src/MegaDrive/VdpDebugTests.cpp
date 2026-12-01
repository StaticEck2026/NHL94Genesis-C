#include "VdpTestFixture.h"

#include <doctest/doctest.h>

#include <random>

using namespace Slapshot::MegaDrive;
using namespace Slapshot::MegaDrive::VdpTest;

namespace {
	uint32_t Rgba(uint32_t index) { return VdpFixture::Rgba(index); }

	// A scene with every layer in use, raster interrupts enabled and scroll tables filled in.
	void BuildBusyScene(VdpFixture& f)
	{
		std::mt19937 random(987654321u);
		f.Reg(0, 0x14);
		f.Reg(1, 0x74);
		f.Reg(7, 0x2B);
		f.Reg(10, 7);
		f.Reg(11, 0x07);
		f.Reg(12, 0x89);
		f.Reg(17, 0x85);
		f.Reg(18, 0x03);
		for (uint32_t i = 0; i < 64 * 32; i++)
		{
			f.VramWord(VdpFixture::PlaneABase + i * 2, static_cast<uint16_t>((random() & 0xF800) | (random() % 18)));
			f.VramWord(VdpFixture::PlaneBBase + i * 2, static_cast<uint16_t>((random() & 0xF800) | (random() % 18)));
			f.VramWord(VdpFixture::WindowBase + i * 2, static_cast<uint16_t>((random() & 0xF800) | (random() % 18)));
		}
		for (uint32_t line = 0; line < 224; line++)
			f.HScroll(line, static_cast<uint16_t>(random()), static_cast<uint16_t>(random()));
		for (uint32_t i = 0; i < 40; i++)
			f.Vsram(i, static_cast<uint16_t>(random()));
		for (uint32_t i = 0; i < 40; i++)
		{
			f.Sprite(i, static_cast<int32_t>(random() % 340) - 10, static_cast<int32_t>(random() % 240) - 10,
				1 + random() % 4, 1 + random() % 4, i + 1 < 40 ? i + 1 : 0, static_cast<uint16_t>((random() & 0xF800) | (1 + random() % 16)));
		}
	}

	// What a program might do from its interrupt handlers; applied identically to both machines.
	void RunLineWithHandlers(Vdp& vdp)
	{
		vdp.BeginLine();
		vdp.SetLineProgress(1500);
		if (vdp.GetInterruptLevel() == 6)
			vdp.AcknowledgeInterrupt(6);
		vdp.EnterHBlank();
		if (vdp.GetInterruptLevel() == 4)
		{
			vdp.AcknowledgeInterrupt(4);
			vdp.WriteControl(static_cast<uint16_t>(0x8700 | (vdp.GetLine() & 0x3F)));
		}
		vdp.EndLine();
	}
}

TEST_SUITE("Vdp debug and state")
{
	TEST_CASE("RenderPalettes writes the 64 CRAM colours in order")
	{
		VdpFixture f;
		std::array<uint32_t, 64> palette{};
		f.Video.RenderPalettes(palette.data());
		for (uint32_t i = 0; i < 64; i++)
			CHECK(palette[i] == Rgba(i));
	}

	TEST_CASE("RenderTiles lays tiles out in rows with the chosen palette line")
	{
		VdpFixture f;
		std::vector<uint32_t> image;
		uint32_t width = 0;
		uint32_t height = 0;
		f.Video.RenderTiles(2, 1, 5, 4, image, width, height);
		REQUIRE(width == 32);
		REQUIRE(height == 16);
		REQUIRE(image.size() == 32 * 16);

		for (uint32_t y = 0; y < 16; y++)
		{
			for (uint32_t x = 0; x < 32; x++)
			{
				const uint32_t slot = (y / 8) * 4 + x / 8;
				// Five tiles: slots 0-4 are solid colours 1-5; the three unused slots stay clear.
				const uint32_t expected = slot < 5 ? Rgba(0x20 + slot + 1) : 0u;
				REQUIRE(image[y * 32 + x] == expected);
			}
		}
	}

	TEST_CASE("RenderTiles draws tile pixels unflipped and can make colour 0 transparent")
	{
		VdpFixture f;
		std::vector<uint32_t> image;
		uint32_t width = 0;
		uint32_t height = 0;
		f.Video.RenderTiles(1, VdpFixture::CornerTile, 1, 1, image, width, height);
		REQUIRE(width == 8);
		REQUIRE(height == 8);
		CHECK(image[0] == Rgba(0x11));
		CHECK(image[7] == Rgba(0x12));
		CHECK(image[56] == Rgba(0x13));
		CHECK(image[63] == Rgba(0x14));
		CHECK(image[27] == Rgba(0x15));

		f.Video.RenderTiles(3, 0, 1, 1, image, width, height, false);
		CHECK(image[0] == Rgba(0x30));
		f.Video.RenderTiles(3, 0, 1, 1, image, width, height, true);
		CHECK(image[0] == 0u);
	}

	TEST_CASE("RenderTiles tolerates odd arguments")
	{
		VdpFixture f;
		std::vector<uint32_t> image;
		uint32_t width = 0;
		uint32_t height = 0;

		// Zero tiles per row is treated as one.
		f.Video.RenderTiles(0, 1, 2, 0, image, width, height);
		CHECK(width == 8);
		CHECK(height == 16);
		CHECK(image[8 * 8] == Rgba(0x02));

		// Tile indices wrap at 2048.
		f.SolidTile(2047, 9);
		f.Video.RenderTiles(0, 2047, 3, 3, image, width, height);
		CHECK(image[0] == Rgba(0x09));
		CHECK(image[8] == Rgba(0x00));
		CHECK(image[16] == Rgba(0x01));

		// No tiles: an empty picture.
		f.Video.RenderTiles(0, 0, 0, 16, image, width, height);
		CHECK(height == 0);
		CHECK(image.empty());

		// A huge count is limited to the 2048 tiles that exist.
		f.Video.RenderTiles(0, 0, 0xFFFFFFFFu, 64, image, width, height);
		CHECK(width == 512);
		CHECK(height == 256);
	}

	TEST_CASE("RenderPlane draws a whole plane unscrolled with flips and palettes")
	{
		VdpFixture f;
		f.CellA(3, 2, VdpFixture::CornerTile | VdpFixture::HFlip | VdpFixture::Palette(1));
		f.CellA(63, 31, 7);
		f.HScroll(0, 100, 100);
		f.Vsram(0, 50);

		std::vector<uint32_t> image;
		uint32_t width = 0;
		uint32_t height = 0;
		f.Video.RenderPlane(Vdp::Plane::A, image, width, height);
		REQUIRE(width == 512);
		REQUIRE(height == 256);
		REQUIRE(image.size() == 512 * 256);

		CHECK(image[16 * 512 + 24] == Rgba(0x12));
		CHECK(image[16 * 512 + 31] == Rgba(0x11));
		CHECK(image[23 * 512 + 24] == Rgba(0x14));
		CHECK(image[255 * 512 + 511] == Rgba(0x07));
		// Empty cells are transparent.
		CHECK(image[0] == 0u);
		CHECK(image[16 * 512 + 32] == 0u);
	}

	TEST_CASE("RenderPlane follows the plane size register and the window width")
	{
		VdpFixture f;
		std::vector<uint32_t> image;
		uint32_t width = 0;
		uint32_t height = 0;

		f.Reg(16, 0x11);
		f.Cell(VdpFixture::PlaneBBase, 64, 1, 63, 6 | VdpFixture::Palette(2));
		f.Video.RenderPlane(Vdp::Plane::B, image, width, height);
		CHECK(width == 512);
		CHECK(height == 512);
		CHECK(image[(63 * 8) * 512 + 8] == Rgba(0x26));

		f.CellW(63, 1, 4);
		f.Video.RenderPlane(Vdp::Plane::Window, image, width, height);
		CHECK(width == 512);
		CHECK(height == 256);
		CHECK(image[8 * 512 + 63 * 8] == Rgba(0x04));

		f.Reg(12, 0x00);
		f.Video.RenderPlane(Vdp::Plane::Window, image, width, height);
		CHECK(width == 256);
		CHECK(height == 256);
		// The same word is cell (31, 3) of the 32-wide table.
		CHECK(image[(3 * 8) * 256 + 31 * 8] == Rgba(0x04));
	}

	TEST_CASE("GetSprites decodes the attribute table in link order")
	{
		VdpFixture f;
		f.Sprite(0, 10, 20, 1, 1, 5, 0x123);
		f.Sprite(5, -30, 200, 4, 2, 2, static_cast<uint16_t>(0x7FF | VdpFixture::Priority | VdpFixture::Palette(3) | VdpFixture::HFlip));
		f.Sprite(2, 319, -8, 2, 4, 0, static_cast<uint16_t>(0x001 | VdpFixture::Palette(1) | VdpFixture::VFlip));
		f.Sprite(1, 50, 50, 1, 1, 0, 0x055);     // not in the list

		const std::vector<Vdp::SpriteInfo> sprites = f.Video.GetSprites();
		REQUIRE(sprites.size() == 3);

		CHECK(sprites[0].Index == 0);
		CHECK(sprites[0].X == 10);
		CHECK(sprites[0].Y == 20);
		CHECK(sprites[0].Width == 8);
		CHECK(sprites[0].Height == 8);
		CHECK(sprites[0].Tile == 0x123);
		CHECK(sprites[0].Palette == 0);
		CHECK(!sprites[0].Priority);
		CHECK(!sprites[0].HFlip);
		CHECK(!sprites[0].VFlip);
		CHECK(sprites[0].Link == 5);

		CHECK(sprites[1].Index == 5);
		CHECK(sprites[1].X == -30);
		CHECK(sprites[1].Y == 200);
		CHECK(sprites[1].Width == 32);
		CHECK(sprites[1].Height == 16);
		CHECK(sprites[1].Tile == 0x7FF);
		CHECK(sprites[1].Palette == 3);
		CHECK(sprites[1].Priority);
		CHECK(sprites[1].HFlip);
		CHECK(!sprites[1].VFlip);
		CHECK(sprites[1].Link == 2);

		CHECK(sprites[2].Index == 2);
		CHECK(sprites[2].X == 319);
		CHECK(sprites[2].Y == -8);
		CHECK(sprites[2].Width == 16);
		CHECK(sprites[2].Height == 32);
		CHECK(sprites[2].Tile == 1);
		CHECK(sprites[2].Palette == 1);
		CHECK(!sprites[2].Priority);
		CHECK(!sprites[2].HFlip);
		CHECK(sprites[2].VFlip);
		CHECK(sprites[2].Link == 0);
	}

	TEST_CASE("GetSprites stops at the sprite count of the mode when the links loop")
	{
		VdpFixture f40(true);
		f40.Sprite(0, 0, 0, 1, 1, 1, 1);
		f40.Sprite(1, 0, 0, 1, 1, 0x7F, 1);
		CHECK(f40.Video.GetSprites().size() == 2);     // link 127 does not exist

		VdpFixture f32(false);
		f32.Sprite(0, 0, 0, 1, 1, 1, 1);
		f32.Sprite(1, 0, 0, 1, 1, 0, 1);
		f32.Sprite(1, 0, 0, 1, 1, 1, 1);
		CHECK(f32.Video.GetSprites().size() == 64);
	}

	TEST_CASE("A state saved in the middle of a frame restores to an identical machine")
	{
		VdpFixture original;
		BuildBusyScene(original);
		for (uint32_t i = 0; i < 100; i++)
			RunLineWithHandlers(original.Video);

		// Stop in the middle of line 100 with a command half written and a fill armed.
		original.Video.BeginLine();
		original.Video.SetLineProgress(1234);
		original.Reg(15, 1);
		original.Reg(19, 0x20);
		original.Reg(20, 0x00);
		original.Reg(23, 0x80);
		original.Command(0x21, 0x9000);
		original.Video.WriteControl(0x4123);

		std::vector<uint8_t> state;
		original.Video.Serialize(state);

		Vdp restored;
		REQUIRE(restored.Deserialize(state));

		std::vector<uint8_t> stateAgain;
		restored.Serialize(stateAgain);
		CHECK(state == stateAgain);

		CHECK(restored.GetLine() == 100);
		CHECK(restored.ReadHVCounter() == original.Video.ReadHVCounter());
		CHECK(restored.GetInterruptLevel() == original.Video.GetInterruptLevel());
		CHECK(restored.GetVideoStandard() == original.Video.GetVideoStandard());

		// Finish the pending command and trigger the fill on both.
		for (Vdp* vdp : { &original.Video, &restored })
		{
			vdp->WriteControl(0x0002);
			vdp->WriteData(0x5A00);
			vdp->WriteControl(0x8F02);
			vdp->EnterHBlank();
			vdp->EndLine();
		}
		CHECK(restored.ReadStatus() == original.Video.ReadStatus());

		// Run both to the end of this frame and through two whole frames.
		while (original.Video.GetLine() != 0)
		{
			RunLineWithHandlers(original.Video);
			RunLineWithHandlers(restored);
		}
		for (uint32_t i = 0; i < 2 * 262; i++)
		{
			RunLineWithHandlers(original.Video);
			RunLineWithHandlers(restored);
		}

		const uint32_t* a = original.Video.GetFramebuffer();
		const uint32_t* b = restored.GetFramebuffer();
		uint32_t differences = 0;
		for (uint32_t y = 0; y < 224; y++)
		{
			for (uint32_t x = 0; x < 320; x++)
				differences += a[y * Vdp::MaxWidth + x] != b[y * Vdp::MaxWidth + x] ? 1 : 0;
		}
		CHECK(differences == 0);
		CHECK(restored.ReadStatus() == original.Video.ReadStatus());

		original.Video.Serialize(state);
		restored.Serialize(stateAgain);
		CHECK(state == stateAgain);

		// The scene is not trivially uniform, so the comparison above means something.
		uint32_t distinct = 0;
		for (uint32_t x = 1; x < 320; x++)
			distinct += a[100 * Vdp::MaxWidth + x] != a[100 * Vdp::MaxWidth + x - 1] ? 1 : 0;
		CHECK(distinct > 10);
	}

	TEST_CASE("The sprite masking state carried from the previous line survives a save")
	{
		// The scene of the "x = 0 after an overflowing line" rendering test, saved between the
		// overflowing line and the line the mask applies to.
		VdpFixture original;
		original.Sprite(0, -128, 108, 1, 1, 1, 4);
		original.Sprite(1, 40, 108, 1, 1, 2, 2);
		for (uint32_t i = 2; i <= 12; i++)
			original.Sprite(i, -64, 100, 4, 1, i < 12 ? i + 1 : 0, 1);
		original.RunLines(108);

		std::vector<uint8_t> state;
		original.Video.Serialize(state);
		Vdp restored;
		REQUIRE(restored.Deserialize(state));
		for (uint32_t i = 0; i < 2; i++)
		{
			restored.BeginLine();
			restored.EnterHBlank();
			restored.EndLine();
		}
		const uint32_t* frame = restored.GetFramebuffer();
		CHECK(frame[108 * Vdp::MaxWidth + 40] == Rgba(0x00));
		CHECK(frame[109 * Vdp::MaxWidth + 40] == Rgba(0x02));
	}

	TEST_CASE("A PAL state restores the video standard")
	{
		VdpFixture original;
		original.Video.SetVideoStandard(VideoStandard::PAL);
		original.RunLines(300);
		std::vector<uint8_t> state;
		original.Video.Serialize(state);

		Vdp restored;
		REQUIRE(restored.Deserialize(state));
		CHECK(restored.GetVideoStandard() == VideoStandard::PAL);
		CHECK(restored.GetLinesPerFrame() == 313);
		CHECK(restored.GetLine() == 300);
	}

	TEST_CASE("Malformed state data is rejected and leaves the VDP unchanged")
	{
		VdpFixture f;
		BuildBusyScene(f);
		f.RunLines(37);

		std::vector<uint8_t> good;
		f.Video.Serialize(good);
		REQUIRE(good.size() > 65536);

		Vdp target;
		target.SetRegister(7, 0x11);
		target.WriteVRAM8(0x1234, 0x77);
		std::vector<uint8_t> before;
		target.Serialize(before);

		const auto rejects = [&](const std::vector<uint8_t>& data)
		{
			const bool accepted = target.Deserialize(data);
			std::vector<uint8_t> after;
			target.Serialize(after);
			return !accepted && after == before;
		};

		SUBCASE("empty")
		{
			CHECK(rejects({}));
		}
		SUBCASE("truncated")
		{
			for (size_t size : { size_t{ 1 }, size_t{ 7 }, size_t{ 8 }, size_t{ 100 }, size_t{ 264 }, good.size() - 1 })
			{
				std::vector<uint8_t> data(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(size));
				CHECK(rejects(data));
			}
		}
		SUBCASE("too long")
		{
			std::vector<uint8_t> data = good;
			data.push_back(0);
			CHECK(rejects(data));
		}
		SUBCASE("wrong magic")
		{
			std::vector<uint8_t> data = good;
			data[0] ^= 0xFF;
			CHECK(rejects(data));
		}
		SUBCASE("wrong version")
		{
			std::vector<uint8_t> data = good;
			data[4] = 99;
			CHECK(rejects(data));
		}
		SUBCASE("unknown video standard")
		{
			std::vector<uint8_t> data = good;
			data[8] = 2;
			CHECK(rejects(data));
		}
		SUBCASE("a flag that is neither 0 nor 1")
		{
			// Offsets 36 and 37 are the command latch flags, 43 onward the status flags.
			for (size_t offset : { size_t{ 36 }, size_t{ 37 }, size_t{ 40 }, size_t{ 43 }, size_t{ 50 } })
			{
				std::vector<uint8_t> data = good;
				data[offset] = 2;
				CHECK(rejects(data));
			}
		}
		SUBCASE("a line number outside the frame")
		{
			std::vector<uint8_t> data = good;
			data[51] = 0x06;     // line 262 on an NTSC machine
			data[52] = 0x01;
			CHECK(rejects(data));
		}
		SUBCASE("colour or scroll values with bits that cannot be stored")
		{
			std::vector<uint8_t> data = good;
			data[56] = 0x01;     // CRAM entry 0, bit 0
			CHECK(rejects(data));
			data = good;
			data[56 + 128 + 1] = 0x08;     // VSRAM entry 0, bit 11
			CHECK(rejects(data));
		}
		SUBCASE("every single-byte corruption of the header is either rejected or harmless")
		{
			// Flipping any header byte to 0xFF must never crash; when the result is still accepted the
			// machine has to be able to draw frames from it.
			for (size_t offset = 0; offset < 264; offset++)
			{
				std::vector<uint8_t> data = good;
				data[offset] = 0xFF;
				Vdp scratch;
				if (scratch.Deserialize(data))
				{
					REQUIRE(scratch.GetLine() < scratch.GetLinesPerFrame());
					for (uint32_t i = 0; i < 2 * 313; i++)
					{
						scratch.BeginLine();
						scratch.EnterHBlank();
						scratch.EndLine();
					}
				}
			}
		}
		SUBCASE("random bytes of the right size")
		{
			std::mt19937 random(424242u);
			uint32_t accepted = 0;
			for (uint32_t attempt = 0; attempt < 20; attempt++)
			{
				std::vector<uint8_t> data(good.size());
				for (uint8_t& value : data)
					value = static_cast<uint8_t>(random());
				// Half of the attempts keep a valid magic and version so the field checks are reached.
				if (attempt & 1)
					std::copy(good.begin(), good.begin() + 8, data.begin());
				Vdp scratch;
				accepted += scratch.Deserialize(data) ? 1 : 0;
			}
			CHECK(accepted == 0);
		}

		// The good state is still accepted afterwards.
		CHECK(target.Deserialize(good));
		CHECK(target.GetLine() == 37);
		CHECK(target.GetRegister(7) == 0x2B);
	}
}
