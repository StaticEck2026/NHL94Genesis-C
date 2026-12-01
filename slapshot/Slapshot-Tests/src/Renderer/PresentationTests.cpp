#include <doctest/doctest.h>

#include "Renderer/RendererTestUtils.h"
#include "TestUtils.h"

#include "Slapshot/Renderer/EditorCamera.h"
#include "Slapshot/Renderer/Palette.h"
#include "Slapshot/Renderer/PostProcess.h"
#include "Slapshot/Renderer/ViewportScaler.h"

using namespace Slapshot;
using namespace Slapshot::Tests;

TEST_CASE("Integer scaling picks the largest whole multiple that fits and centres it")
{
	// 320x224 on a 1440x900 Retina framebuffer: 4x = 1280x896.
	PixelRect rect = ViewportScaler::Compute(1440, 900, 320, 224, ScaleMode::IntegerScale);
	CHECK(rect == PixelRect{ 80, 2, 1280, 896 });

	// Smaller than the source: never below 1x, overflows symmetrically.
	rect = ViewportScaler::Compute(200, 100, 320, 224, ScaleMode::IntegerScale);
	CHECK(rect.Width == 320);
	CHECK(rect.Height == 224);
	CHECK(rect.X == -60);
	CHECK(rect.Y == -62);

	rect = ViewportScaler::Compute(1000, 1000, 320, 224, ScaleMode::Fit);
	CHECK(rect.Width == 1000);
	CHECK(rect.Height == 700);
	CHECK(rect.Y == 150);

	CHECK(ViewportScaler::Compute(1000, 500, 320, 224, ScaleMode::Stretch) == PixelRect{ 0, 0, 1000, 500 });

	// Non-square pixels: 8:7 widens the picture.
	rect = ViewportScaler::Compute(2000, 1000, 256, 224, ScaleMode::IntegerScale, 8.0f / 7.0f);
	CHECK(rect.Height == 896);
	CHECK(rect.Width == static_cast<uint32_t>(std::lround(256.0 * 8.0 / 7.0 * 4.0)));

	CHECK(ViewportScaler::Compute(0, 100, 320, 224, ScaleMode::Fit) == PixelRect{});
	CHECK(ViewportScaler::Compute(100, 100, 0, 224, ScaleMode::Fit) == PixelRect{});
	// A nonsensical aspect ratio falls back to square pixels.
	CHECK(ViewportScaler::Compute(640, 448, 320, 224, ScaleMode::IntegerScale, -1.0f) == PixelRect{ 0, 0, 640, 448 });
}

TEST_CASE("Blitting scales pixel-perfectly with nearest filtering")
{
	Image source(2, 2);
	source.SetPixel(0, 0, PackRGBA(255, 0, 0));
	source.SetPixel(1, 0, PackRGBA(0, 255, 0));
	source.SetPixel(0, 1, PackRGBA(0, 0, 255));
	source.SetPixel(1, 1, PackRGBA(255, 255, 255));

	Image target(10, 10, PackRGBA(9, 9, 9));
	PostProcess::Blit(source, target, { 1, 1, 6, 6 }, false, {});

	CHECK(target.GetPixel(0, 0) == PackRGBA(9, 9, 9));
	CHECK(target.GetPixel(7, 7) == PackRGBA(9, 9, 9));
	for (uint32_t y = 1; y < 7; y++)
	{
		for (uint32_t x = 1; x < 7; x++)
		{
			uint32_t expected = source.GetPixel((x - 1) / 3, (y - 1) / 3);
			CHECK(target.GetPixel(x, y) == expected);
		}
	}

	// A rectangle hanging off the edges is clipped without touching memory outside the image.
	PostProcess::Blit(source, target, { -5, -5, 30, 30 }, true, {});
	PostProcess::Blit(source, target, { 50, 50, 4, 4 }, false, {});
	PostProcess::Blit(Image(), target, { 0, 0, 4, 4 }, false, {});
}

TEST_CASE("CRT scanlines darken line boundaries and the vignette darkens corners")
{
	PostProcessSettings settings;
	settings.CRTEnabled = true;
	settings.ScanlineIntensity = 0.5f;
	settings.MaskIntensity = 0.0f;
	settings.Vignette = 0.0f;

	glm::vec3 white(1.0f);
	glm::vec3 centre = PostProcess::ApplyCRT(white, { 0.5f, 0.5f }, 10.5f, 0, settings);
	glm::vec3 edge = PostProcess::ApplyCRT(white, { 0.5f, 0.5f }, 10.0f, 0, settings);
	CHECK(centre.r == doctest::Approx(1.0f));
	CHECK(edge.r == doctest::Approx(0.5f));

	settings.ScanlineIntensity = 0.0f;
	settings.Vignette = 0.5f;
	glm::vec3 corner = PostProcess::ApplyCRT(white, { 0.0f, 0.0f }, 10.5f, 0, settings);
	CHECK(corner.r == doctest::Approx(0.5f));
	CHECK(PostProcess::ApplyCRT(white, { 0.5f, 0.5f }, 10.5f, 0, settings).r == doctest::Approx(1.0f));

	settings.Vignette = 0.0f;
	settings.MaskIntensity = 0.3f;
	glm::vec3 column0 = PostProcess::ApplyCRT(white, { 0.5f, 0.5f }, 10.5f, 0, settings);
	glm::vec3 column1 = PostProcess::ApplyCRT(white, { 0.5f, 0.5f }, 10.5f, 1, settings);
	CHECK(column0.r == doctest::Approx(1.0f));
	CHECK(column0.g == doctest::Approx(0.7f));
	CHECK(column1.g == doctest::Approx(1.0f));

	// End to end: a scaled white image gets dark rows between source lines.
	Image source(4, 4, PackRGBA(255, 255, 255));
	Image target(4, 16);
	PostProcessSettings crt;
	crt.CRTEnabled = true;
	crt.MaskIntensity = 0.0f;
	crt.Vignette = 0.0f;
	crt.ScanlineIntensity = 0.8f;
	PostProcess::Blit(source, target, { 0, 0, 4, 16 }, false, crt);
	CHECK((target.GetPixel(1, 0) & 0xFF) < (target.GetPixel(1, 2) & 0xFF));
}

TEST_CASE("Bloom spreads light from bright pixels only")
{
	Image source(9, 9, PackRGBA(20, 20, 20));
	source.SetPixel(4, 4, PackRGBA(255, 255, 255));

	Image bloom = PostProcess::ExtractBloom(source, 0.5f, 1.0f);
	CHECK((bloom.GetPixel(4, 4) & 0xFF) > 0);
	CHECK((bloom.GetPixel(5, 4) & 0xFF) > 0);
	CHECK((bloom.GetPixel(4, 4) & 0xFF) > (bloom.GetPixel(5, 4) & 0xFF));
	CHECK((bloom.GetPixel(0, 0) & 0xFF) == 0);

	PostProcessSettings settings;
	settings.BloomEnabled = true;
	settings.BloomThreshold = 0.5f;
	settings.BloomIntensity = 1.0f;
	Image target(9, 9);
	PostProcess::Blit(source, target, { 0, 0, 9, 9 }, false, settings);
	CHECK((target.GetPixel(5, 4) & 0xFF) > 20);
	CHECK((target.GetPixel(0, 0) & 0xFF) == 20);
}

TEST_CASE("The renderer blits textures to the bound target with post-processing")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(8, 8);
	Image image(2, 2, PackRGBA(0, 255, 0));
	RenderCommand::Blit(Texture2D::Create(image), { 2, 2, 4, 4 });
	Image result = framebuffer->ReadColor();
	CHECK(result.GetPixel(3, 3) == PackRGBA(0, 255, 0));
	CHECK(result.GetPixel(0, 0) == PackRGBA(0, 0, 0));
}

TEST_CASE("Palettes hold rows of colours, swap, cycle and load from CRAM and files")
{
	RendererFixture renderer;
	Palette palette(2);
	CHECK(palette.GetRowCount() == 2);
	CHECK(palette.GetColor(0, 0) == 0);

	palette.SetColor(0, 1, PackRGBA(1, 2, 3));
	palette.SetColor(5, 1, PackRGBA(1, 2, 3));
	palette.SetColor(0, 99, PackRGBA(1, 2, 3));
	CHECK(palette.GetColor(0, 1) == PackRGBA(1, 2, 3));
	CHECK(palette.GetColor(5, 1) == 0);

	palette.CopyRow(0, 1);
	CHECK(palette.GetColor(1, 1) == PackRGBA(1, 2, 3));

	for (uint32_t i = 1; i <= 3; i++)
		palette.SetColor(0, i, PackRGBA(static_cast<uint8_t>(i), 0, 0));
	palette.RotateRow(0, 1, 3, 1);
	CHECK(palette.GetColor(0, 1) == PackRGBA(3, 0, 0));
	CHECK(palette.GetColor(0, 2) == PackRGBA(1, 0, 0));
	palette.RotateRow(0, 1, 3, -1);
	CHECK(palette.GetColor(0, 1) == PackRGBA(1, 0, 0));
	palette.RotateRow(0, 3, 1, 1); // invalid range: ignored

	// The texture mirrors the colours and follows changes.
	const Ref<Texture2D>& texture = palette.GetTexture();
	REQUIRE(texture);
	CHECK(texture->GetWidth() == 16);
	CHECK(texture->GetHeight() == 2);

	std::vector<uint16_t> cram(64, 0);
	cram[1] = 0x000E;  // red 7
	cram[17] = 0x0E00; // blue 7
	cram[16] = 0x0EEE;
	Palette fromCram(4);
	fromCram.SetFromCRAM(cram);
	CHECK(fromCram.GetColor(0, 1) == PackRGBA(255, 0, 0));
	CHECK(fromCram.GetColor(1, 1) == PackRGBA(0, 0, 255));
	// Colour 0 is transparent even when CRAM holds a colour there.
	CHECK((fromCram.GetColor(1, 0) >> 24) == 0);
	CHECK(Palette::ColorFromCRAM(0x0000) == PackRGBA(0, 0, 0));

	Image image(3, 1);
	image.SetPixel(0, 0, PackRGBA(3, 0, 0, 0));
	image.SetPixel(1, 0, PackRGBA(250, 0, 0));
	image.SetPixel(2, 0, PackRGBA(2, 1, 0));
	std::vector<uint8_t> indices = palette.IndexImage(image, 0);
	CHECK(indices == std::vector<uint8_t>{ 0, 3, 2 });
	CHECK(palette.IndexImage(image, 9).empty());

	TempDirectory directory;
	REQUIRE(palette.SaveToFile(directory / "p.sspal"));
	Ref<Palette> loaded = Palette::LoadFromFile(directory / "p.sspal");
	REQUIRE(loaded);
	for (uint32_t row = 0; row < 2; row++)
		for (uint32_t i = 0; i < 16; i++)
			CHECK(loaded->GetColor(row, i) == palette.GetColor(row, i));

	QuietLog quiet;
	directory.Write("bad1.sspal", "{}");
	directory.Write("bad2.sspal", R"({ "Rows": [ ["#GGGGGG"] ] })");
	directory.Write("bad3.sspal", R"({ "Rows": [ [1, 2, 3] ] })");
	directory.Write("bad4.sspal", R"({ "Rows": [ ["#000000","#000000","#000000","#000000","#000000","#000000","#000000","#000000","#000000","#000000","#000000","#000000","#000000","#000000","#000000","#000000","#000000"] ] })");
	for (const char* name : { "bad1.sspal", "bad2.sspal", "bad3.sspal", "bad4.sspal", "missing.sspal" })
		CHECK_MESSAGE(Palette::LoadFromFile(directory / name) == nullptr, name);
}

TEST_CASE("Images encode to PNG, decode back and hash their contents")
{
	Image image(3, 2);
	image.SetPixel(2, 1, PackRGBA(10, 20, 30, 40));
	std::vector<uint8_t> png = image.EncodePNG();
	REQUIRE_FALSE(png.empty());
	auto decoded = Image::LoadFromMemory(png);
	REQUIRE(decoded);
	CHECK(decoded->Pixels == image.Pixels);
	CHECK(decoded->Hash() == image.Hash());

	Image other = image;
	other.SetPixel(0, 0, 1);
	CHECK(other.Hash() != image.Hash());
	CHECK(Image(3, 2).Hash() != Image(2, 3).Hash());

	const uint8_t garbage[] = { 1, 2, 3, 4 };
	CHECK_FALSE(Image::LoadFromMemory(garbage));
	CHECK_FALSE(Image::LoadFromMemory({}));
	CHECK(Image().EncodePNG().empty());
	CHECK(image.GetPixel(99, 99) == 0);
	image.SetPixel(99, 99, 5);
}

TEST_CASE("The editor camera pans, zooms and converts between screen and world")
{
	EditorCamera camera(200.0f, 100.0f);
	camera.SetZoom(10.0f);

	CHECK(camera.ScreenToWorld({ 100.0f, 50.0f }) == glm::vec2(0.0f, 0.0f));
	CHECK(camera.ScreenToWorld({ 200.0f, 0.0f }) == glm::vec2(10.0f, 5.0f));
	glm::vec2 roundTrip = camera.WorldToScreen(camera.ScreenToWorld({ 37.0f, 81.0f }));
	CHECK(roundTrip.x == doctest::Approx(37.0f));
	CHECK(roundTrip.y == doctest::Approx(81.0f));

	// Dragging the mouse right by 10 pixels moves the camera left by 1 unit.
	camera.Pan({ 10.0f, 0.0f });
	CHECK(camera.GetPosition().x == doctest::Approx(-1.0f));

	MouseScrolledEvent scroll(0.0f, 1.0f);
	camera.OnEvent(scroll);
	CHECK(camera.GetZoom() == doctest::Approx(9.0f));
	camera.SetZoom(-5.0f);
	CHECK(camera.GetZoom() > 0.0f);

	// The world origin projects to the clip-space position matching its screen position.
	camera.SetPosition({ 0.0f, 0.0f });
	camera.SetZoom(10.0f);
	glm::vec4 clip = camera.GetViewProjection() * glm::vec4(5.0f, 2.5f, 0.0f, 1.0f);
	CHECK(clip.x == doctest::Approx(0.5f));
	CHECK(clip.y == doctest::Approx(0.5f));
}
