#include <doctest/doctest.h>

#include "Renderer/RendererTestUtils.h"
#include "TestUtils.h"

#include "Slapshot/Renderer/Palette.h"
#include "Slapshot/Renderer/SubTexture2D.h"

using namespace Slapshot;
using namespace Slapshot::Tests;

namespace {

	constexpr uint32_t Black = PackRGBA(0, 0, 0);
	constexpr uint32_t Red = PackRGBA(255, 0, 0);
	constexpr uint32_t Green = PackRGBA(0, 255, 0);
	constexpr uint32_t Blue = PackRGBA(0, 0, 255);
	constexpr uint32_t White = PackRGBA(255, 255, 255);

	// 2x2 texture: red, green on the top row; blue, white on the bottom row.
	Ref<Texture2D> CreateFourColorTexture(TextureFilter filter = TextureFilter::Nearest)
	{
		Image image(2, 2);
		image.SetPixel(0, 0, Red);
		image.SetPixel(1, 0, Green);
		image.SetPixel(0, 1, Blue);
		image.SetPixel(1, 1, White);
		return Texture2D::Create(image, filter);
	}

}

TEST_CASE("A colored quad covers exactly its pixels and leaves the rest cleared")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(16, 16);

	Renderer2D::BeginScene(PixelProjection(16, 16));
	// Centre (8, 8), size 4x4: world x 6..10, y 6..10. World y is up, so image rows 6..9.
	Renderer2D::DrawQuad(glm::vec2(8.0f, 8.0f), glm::vec2(4.0f, 4.0f), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	uint32_t redPixels = 0;
	for (uint32_t y = 0; y < 16; y++)
	{
		for (uint32_t x = 0; x < 16; x++)
		{
			bool inside = x >= 6 && x < 10 && y >= 6 && y < 10;
			CHECK(image.GetPixel(x, y) == (inside ? Red : Black));
			redPixels += image.GetPixel(x, y) == Red;
		}
	}
	CHECK(redPixels == 16);
}

TEST_CASE("World y points up: a quad near the top of the world is near the top of the image")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(8, 8);

	Renderer2D::BeginScene(PixelProjection(8, 8));
	Renderer2D::DrawQuad(glm::vec2(1.0f, 7.0f), glm::vec2(2.0f, 2.0f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f));
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	CHECK(image.GetPixel(0, 0) == Green);
	CHECK(image.GetPixel(1, 1) == Green);
	CHECK(image.GetPixel(0, 7) == Black);
}

TEST_CASE("A textured quad maps the image's top-left texel to the quad's top-left corner")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(8, 8);

	Renderer2D::BeginScene(PixelProjection(8, 8));
	Renderer2D::DrawQuad(glm::vec2(4.0f, 4.0f), glm::vec2(8.0f, 8.0f), CreateFourColorTexture());
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	CHECK(image.GetPixel(0, 0) == Red);
	CHECK(image.GetPixel(3, 3) == Red);
	CHECK(image.GetPixel(4, 0) == Green);
	CHECK(image.GetPixel(7, 3) == Green);
	CHECK(image.GetPixel(0, 4) == Blue);
	CHECK(image.GetPixel(3, 7) == Blue);
	CHECK(image.GetPixel(4, 4) == White);
	CHECK(image.GetPixel(7, 7) == White);
}

TEST_CASE("Sprite flips mirror the texture")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(2, 2);
	glm::mat4 transform = glm::translate(glm::mat4(1.0f), { 1.0f, 1.0f, 0.0f }) * glm::scale(glm::mat4(1.0f), { 2.0f, 2.0f, 1.0f });

	SpriteDrawParams params;
	params.Texture = CreateFourColorTexture();

	SUBCASE("horizontal")
	{
		params.FlipX = true;
		Renderer2D::BeginScene(PixelProjection(2, 2));
		Renderer2D::DrawSprite(transform, params);
		Renderer2D::EndScene();
		Image image = framebuffer->ReadColor();
		CHECK(image.GetPixel(0, 0) == Green);
		CHECK(image.GetPixel(1, 0) == Red);
		CHECK(image.GetPixel(0, 1) == White);
		CHECK(image.GetPixel(1, 1) == Blue);
	}

	SUBCASE("vertical")
	{
		params.FlipY = true;
		Renderer2D::BeginScene(PixelProjection(2, 2));
		Renderer2D::DrawSprite(transform, params);
		Renderer2D::EndScene();
		Image image = framebuffer->ReadColor();
		CHECK(image.GetPixel(0, 0) == Blue);
		CHECK(image.GetPixel(1, 0) == White);
		CHECK(image.GetPixel(0, 1) == Red);
		CHECK(image.GetPixel(1, 1) == Green);
	}
}

TEST_CASE("Sub-textures draw a single cell of a sprite sheet")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(4, 4);
	Ref<Texture2D> sheet = CreateFourColorTexture();

	// Cell (1, 1) of a sheet with 1x1 pixel cells is the white texel.
	Ref<SubTexture2D> cell = SubTexture2D::CreateFromCoords(sheet, { 1.0f, 1.0f }, { 1.0f, 1.0f });

	Renderer2D::BeginScene(PixelProjection(4, 4));
	Renderer2D::DrawQuad(glm::vec3(2.0f, 2.0f, 0.0f), glm::vec2(4.0f, 4.0f), cell);
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	for (uint32_t y = 0; y < 4; y++)
		for (uint32_t x = 0; x < 4; x++)
			CHECK(image.GetPixel(x, y) == White);
}

TEST_CASE("Quads are drawn in submission order with straight-alpha blending")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(4, 4);

	Renderer2D::BeginScene(PixelProjection(4, 4));
	Renderer2D::DrawQuad(glm::vec2(2.0f, 2.0f), glm::vec2(4.0f, 4.0f), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
	Renderer2D::DrawQuad(glm::vec2(2.0f, 2.0f), glm::vec2(2.0f, 2.0f), glm::vec4(0.0f, 0.0f, 1.0f, 0.5f));
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	CHECK(image.GetPixel(0, 0) == Red);
	// 50% blue over red.
	CHECK(image.GetPixel(1, 1) == PackRGBA(128, 0, 128));
	CHECK(image.GetPixel(2, 2) == PackRGBA(128, 0, 128));
}

TEST_CASE("Adjacent quads neither overlap nor leave gaps")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(32, 8);

	// Half-transparent white tiles side by side at fractional positions: a pixel covered twice
	// would be brighter, a pixel missed would stay black.
	Renderer2D::BeginScene(PixelProjection(32, 8));
	for (int i = 0; i < 10; i++)
		Renderer2D::DrawQuad(glm::vec2(1.3f + 3.1f * static_cast<float>(i) + 1.55f, 4.0f), glm::vec2(3.1f, 8.0f), glm::vec4(1.0f, 1.0f, 1.0f, 0.5f));
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	uint32_t covered = 0;
	for (uint32_t x = 0; x < 32; x++)
	{
		uint32_t pixel = image.GetPixel(x, 4);
		CHECK((pixel == Black || pixel == PackRGBA(128, 128, 128)));
		covered += pixel != Black;
	}
	// The strip spans x in [1.3, 32.3): pixel centres 1.5 .. 31.5.
	CHECK(covered == 31);
}

TEST_CASE("Rotated quads are rasterized where the rotation puts them")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(16, 16);

	Renderer2D::BeginScene(PixelProjection(16, 16));
	// A 12x2 bar rotated 90 degrees becomes 2 wide and 12 tall.
	Renderer2D::DrawRotatedQuad(glm::vec3(8.0f, 8.0f, 0.0f), glm::vec2(12.0f, 2.0f), glm::radians(90.0f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f));
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	CHECK(image.GetPixel(7, 3) == Green);
	CHECK(image.GetPixel(8, 12) == Green);
	CHECK(image.GetPixel(3, 8) == Black);
	CHECK(image.GetPixel(12, 8) == Black);
}

TEST_CASE("Entity ids are written for drawn pixels only")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(8, 8);

	Renderer2D::BeginScene(PixelProjection(8, 8));
	Renderer2D::DrawQuad(glm::translate(glm::mat4(1.0f), { 2.0f, 6.0f, 0.0f }) * glm::scale(glm::mat4(1.0f), { 2.0f, 2.0f, 1.0f }), glm::vec4(1.0f), 42);
	// Fully transparent: must not be pickable.
	Renderer2D::DrawQuad(glm::translate(glm::mat4(1.0f), { 6.0f, 2.0f, 0.0f }) * glm::scale(glm::mat4(1.0f), { 2.0f, 2.0f, 1.0f }), glm::vec4(1.0f, 1.0f, 1.0f, 0.0f), 7);
	Renderer2D::EndScene();

	CHECK(framebuffer->ReadEntityID(1, 1) == 42);
	CHECK(framebuffer->ReadEntityID(2, 2) == 42);
	CHECK(framebuffer->ReadEntityID(4, 4) == -1);
	CHECK(framebuffer->ReadEntityID(6, 6) == -1);
	CHECK(framebuffer->ReadEntityID(-1, 0) == -1);
	CHECK(framebuffer->ReadEntityID(8, 0) == -1);

	framebuffer->ClearEntityIDs(-1);
	CHECK(framebuffer->ReadEntityID(1, 1) == -1);
}

TEST_CASE("Indexed textures take their colours from the active palette row")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(2, 1);

	TextureSpecification specification;
	specification.Width = 2;
	specification.Height = 1;
	specification.Format = ImageFormat::R8;
	Ref<Texture2D> indexed = Texture2D::Create(specification);
	const uint8_t indices[2] = { 0, 3 };
	indexed->SetData(indices);

	Ref<Palette> palette = CreateRef<Palette>(2);
	palette->SetColor(0, 3, Red);
	palette->SetColor(1, 3, Blue);

	SpriteDrawParams params;
	params.Texture = indexed;
	glm::mat4 transform = glm::translate(glm::mat4(1.0f), { 1.0f, 0.5f, 0.0f }) * glm::scale(glm::mat4(1.0f), { 2.0f, 1.0f, 1.0f });

	auto draw = [&](int32_t row)
	{
		framebuffer->Bind();
		RenderCommand::Clear();
		params.PaletteRow = row;
		Renderer2D::BeginScene(PixelProjection(2, 1));
		Renderer2D::SetPalette(palette);
		Renderer2D::DrawSprite(transform, params);
		Renderer2D::EndScene();
		return framebuffer->ReadColor();
	};

	Image rowZero = draw(0);
	// Index 0 is transparent: the clear colour shows through.
	CHECK(rowZero.GetPixel(0, 0) == Black);
	CHECK(rowZero.GetPixel(1, 0) == Red);

	// Palette swap by row.
	CHECK(draw(1).GetPixel(1, 0) == Blue);

	// Palette swap by changing a colour: the same texture is recoloured.
	palette->SetColor(0, 3, Green);
	CHECK(draw(0).GetPixel(1, 0) == Green);
}

TEST_CASE("An indexed texture without a palette draws nothing")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(1, 1);

	TextureSpecification specification;
	specification.Format = ImageFormat::R8;
	Ref<Texture2D> indexed = Texture2D::Create(specification);
	const uint8_t index = 5;
	indexed->SetData(std::span<const uint8_t>(&index, 1));

	Renderer2D::BeginScene(PixelProjection(1, 1));
	Renderer2D::DrawQuad(glm::vec2(0.5f, 0.5f), glm::vec2(1.0f, 1.0f), indexed);
	Renderer2D::EndScene();

	CHECK(framebuffer->ReadColor().GetPixel(0, 0) == Black);
}

TEST_CASE("More textures than one batch can hold are split across batches and all drawn")
{
	RendererFixture renderer;
	const uint32_t count = RendererAPI::MaxTextureSlots * 2 + 3;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(count, 1);

	Renderer2D::ResetStats();
	Renderer2D::BeginScene(PixelProjection(count, 1));
	for (uint32_t i = 0; i < count; i++)
	{
		Image image(1, 1, PackRGBA(static_cast<uint8_t>(i + 1), 0, 0));
		Renderer2D::DrawQuad(glm::vec2(static_cast<float>(i) + 0.5f, 0.5f), glm::vec2(1.0f, 1.0f), Texture2D::Create(image));
	}
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	for (uint32_t i = 0; i < count; i++)
		CHECK(image.GetPixel(i, 0) == PackRGBA(static_cast<uint8_t>(i + 1), 0, 0));
	CHECK(Renderer2D::GetStats().QuadCount == count);
	CHECK(Renderer2D::GetStats().DrawCalls == 3);
}

TEST_CASE("Circles are filled inside the radius and empty in the corners")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(32, 32);

	Renderer2D::BeginScene(PixelProjection(32, 32));
	Renderer2D::DrawCircle(glm::translate(glm::mat4(1.0f), { 16.0f, 16.0f, 0.0f }) * glm::scale(glm::mat4(1.0f), { 32.0f, 32.0f, 1.0f }), glm::vec4(1.0f), 1.0f, 0.005f, 9);
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	CHECK(image.GetPixel(16, 16) == White);
	CHECK(image.GetPixel(16, 2) == White);
	CHECK(image.GetPixel(0, 0) == Black);
	CHECK(image.GetPixel(31, 31) == Black);
	CHECK(framebuffer->ReadEntityID(16, 16) == 9);
	CHECK(framebuffer->ReadEntityID(0, 0) == -1);

	SUBCASE("a thin ring is hollow")
	{
		framebuffer->Bind();
		RenderCommand::Clear();
		Renderer2D::BeginScene(PixelProjection(32, 32));
		Renderer2D::DrawCircle(glm::translate(glm::mat4(1.0f), { 16.0f, 16.0f, 0.0f }) * glm::scale(glm::mat4(1.0f), { 32.0f, 32.0f, 1.0f }), glm::vec4(1.0f), 0.2f);
		Renderer2D::EndScene();
		Image ring = framebuffer->ReadColor();
		CHECK(ring.GetPixel(16, 16) == Black);
		CHECK(ring.GetPixel(16, 1) == White);
	}
}

TEST_CASE("Lines and rectangles are drawn along their path")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(16, 16);

	Renderer2D::SetLineWidth(1.0f);
	Renderer2D::BeginScene(PixelProjection(16, 16));
	Renderer2D::DrawLine({ 2.0f, 8.5f, 0.0f }, { 14.0f, 8.5f, 0.0f }, glm::vec4(1.0f, 0.0f, 0.0f, 1.0f), 5);
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	// World y 8.5 is image row 7 (16 - 8.5 = 7.5).
	for (uint32_t x = 2; x < 14; x++)
		CHECK(image.GetPixel(x, 7) == Red);
	CHECK(image.GetPixel(8, 5) == Black);
	CHECK(image.GetPixel(8, 9) == Black);
	CHECK(framebuffer->ReadEntityID(8, 7) == 5);

	framebuffer->Bind();
	RenderCommand::Clear();
	Renderer2D::BeginScene(PixelProjection(16, 16));
	Renderer2D::DrawRect(glm::vec3(8.0f, 8.0f, 0.0f), glm::vec2(8.5f, 8.5f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f));
	Renderer2D::EndScene();
	Image rect = framebuffer->ReadColor();
	CHECK(rect.GetPixel(8, 8) == Black);
	CHECK(rect.GetPixel(8, 3) == Green);
	CHECK(rect.GetPixel(8, 12) == Green);
	CHECK(rect.GetPixel(3, 8) == Green);
	CHECK(rect.GetPixel(12, 8) == Green);
	Renderer2D::SetLineWidth(2.0f);
}

TEST_CASE("Text is drawn with the built-in font and measured consistently")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(64, 16);

	glm::vec2 size = Renderer2D::MeasureString("Hi");
	CHECK(size.x > 0.0f);
	CHECK(size.y > 0.0f);
	CHECK(Renderer2D::MeasureString("Hi there").x > size.x);
	CHECK(Renderer2D::MeasureString("A\nB").y > Renderer2D::MeasureString("A").y);
	CHECK(Renderer2D::MeasureString("") == glm::vec2(0.0f));

	Renderer2D::BeginScene(PixelProjection(64, 16));
	// Line height 12 pixels, top-left at (2, 14).
	Renderer2D::DrawString("Hi", glm::translate(glm::mat4(1.0f), { 2.0f, 14.0f, 0.0f }) * glm::scale(glm::mat4(1.0f), { 12.0f, 12.0f, 1.0f }), glm::vec4(1.0f), 3);
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	uint32_t lit = 0;
	uint32_t litOutside = 0;
	for (uint32_t y = 0; y < 16; y++)
	{
		for (uint32_t x = 0; x < 64; x++)
		{
			if (image.GetPixel(x, y) != White)
				continue;
			lit++;
			if (x < 2 || static_cast<float>(x) > 2.0f + size.x * 12.0f + 1.0f)
				litOutside++;
		}
	}
	CHECK(lit > 10);
	CHECK(litOutside == 0);
}

TEST_CASE("Drawing far outside the target or with non-finite coordinates is harmless")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(4, 4);

	Renderer2D::BeginScene(PixelProjection(4, 4));
	Renderer2D::DrawQuad(glm::vec2(1.0e9f, 1.0e9f), glm::vec2(4.0f, 4.0f), glm::vec4(1.0f));
	Renderer2D::DrawQuad(glm::vec2(std::numeric_limits<float>::quiet_NaN(), 0.0f), glm::vec2(4.0f, 4.0f), glm::vec4(1.0f));
	Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), glm::vec2(std::numeric_limits<float>::infinity(), 4.0f), glm::vec4(1.0f));
	Renderer2D::DrawQuad(glm::vec2(-100.0f, -100.0f), glm::vec2(4.0f, 4.0f), glm::vec4(1.0f));
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	for (uint32_t y = 0; y < 4; y++)
		for (uint32_t x = 0; x < 4; x++)
			CHECK(image.GetPixel(x, y) == Black);
}

TEST_CASE("Linear filtering blends neighbouring texels; nearest does not")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(8, 8);

	Renderer2D::BeginScene(PixelProjection(8, 8));
	Renderer2D::DrawQuad(glm::vec2(4.0f, 4.0f), glm::vec2(8.0f, 8.0f), CreateFourColorTexture(TextureFilter::Linear));
	Renderer2D::EndScene();

	Image image = framebuffer->ReadColor();
	uint32_t blended = image.GetPixel(3, 0);
	CHECK((blended & 0xFF) > 0);
	CHECK((blended & 0xFF) < 255);
	CHECK(((blended >> 8) & 0xFF) > 0);
}

TEST_CASE("Framebuffers resize, reject invalid sizes and expose their colour as a texture")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(4, 4, { 0.0f, 0.0f, 1.0f, 1.0f });
	CHECK(framebuffer->ReadColor().GetPixel(0, 0) == Blue);

	{
		QuietLog quiet;
		framebuffer->Resize(0, 10);
		framebuffer->Resize(Framebuffer::MaxSize + 1, 10);
	}
	CHECK(framebuffer->GetSpecification().Width == 4);

	framebuffer->Resize(8, 2);
	CHECK(framebuffer->GetSpecification().Width == 8);
	CHECK(framebuffer->GetSpecification().Height == 2);
	CHECK(framebuffer->GetColorAttachment()->GetWidth() == 8);
	CHECK(framebuffer->ReadColor().IsValid());

	// Drawing one framebuffer into another through its colour attachment.
	framebuffer->Bind();
	RenderCommand::SetClearColor({ 1.0f, 0.0f, 0.0f, 1.0f });
	RenderCommand::Clear();
	Ref<Framebuffer> second = CreateBoundFramebuffer(2, 2);
	Renderer2D::BeginScene(PixelProjection(2, 2));
	Renderer2D::DrawQuad(glm::vec2(1.0f, 1.0f), glm::vec2(2.0f, 2.0f), framebuffer->GetColorAttachment());
	Renderer2D::EndScene();
	CHECK(second->ReadColor().GetPixel(1, 1) == Red);
}

TEST_CASE("Framebuffer bindings nest and restore the previous target and viewport")
{
	RendererFixture renderer;
	Ref<Framebuffer> outer = CreateBoundFramebuffer(4, 4, { 1.0f, 0.0f, 0.0f, 1.0f });
	RenderCommand::SetViewport(0, 0, 2, 2);

	Ref<Framebuffer> inner = CreateBoundFramebuffer(8, 8, { 0.0f, 1.0f, 0.0f, 1.0f });
	inner->Unbind();

	// Drawing now goes to the outer framebuffer, still with its 2x2 viewport.
	Renderer2D::BeginScene(PixelProjection(2, 2));
	Renderer2D::DrawQuad(glm::vec2(1.0f, 1.0f), glm::vec2(2.0f, 2.0f), glm::vec4(0.0f, 0.0f, 1.0f, 1.0f));
	Renderer2D::EndScene();
	Image image = outer->ReadColor();
	CHECK(image.GetPixel(0, 0) == Blue);
	CHECK(image.GetPixel(3, 3) == Red);
	CHECK(inner->ReadColor().GetPixel(0, 0) == Green);

	// A framebuffer destroyed while lower in the stack is never drawn into afterwards.
	{
		Ref<Framebuffer> doomed = CreateBoundFramebuffer(2, 2);
		Ref<Framebuffer> top = CreateBoundFramebuffer(2, 2);
		doomed.reset();
		top->Unbind();
		RenderCommand::Clear();
	}
	outer->Unbind();
}

TEST_CASE("UI triangles are drawn in pixels with vertex colours, textures and clipping")
{
	RendererFixture renderer;
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(8, 8);

	const UIVertex vertices[] = {
		{ { 0.0f, 0.0f }, { 0.0f, 0.0f }, Red }, { { 8.0f, 0.0f }, { 1.0f, 0.0f }, Red },
		{ { 8.0f, 8.0f }, { 1.0f, 1.0f }, Red }, { { 0.0f, 8.0f }, { 0.0f, 1.0f }, Red }
	};
	const uint32_t indices[] = { 0, 1, 2, 0, 2, 3, 0, 1, 99 };

	UIDrawCommand command;
	command.Vertices = vertices;
	command.Indices = indices;
	command.ClipRect = { 2.0f, 2.0f, 6.0f, 6.0f };
	RenderCommand::DrawUI(command);

	Image image = framebuffer->ReadColor();
	CHECK(image.GetPixel(2, 2) == Red);
	CHECK(image.GetPixel(5, 5) == Red);
	CHECK(image.GetPixel(1, 1) == Black);
	CHECK(image.GetPixel(6, 3) == Black);
	// UI never writes entity ids.
	CHECK(framebuffer->ReadEntityID(3, 3) == -1);

	// Textured: the texture modulates the vertex colour (white here).
	const UIVertex white[] = {
		{ { 0.0f, 0.0f }, { 0.0f, 0.0f }, 0xFFFFFFFF }, { { 8.0f, 0.0f }, { 1.0f, 0.0f }, 0xFFFFFFFF },
		{ { 8.0f, 8.0f }, { 1.0f, 1.0f }, 0xFFFFFFFF }, { { 0.0f, 8.0f }, { 0.0f, 1.0f }, 0xFFFFFFFF }
	};
	command.Vertices = white;
	command.Texture = CreateFourColorTexture();
	command.ClipRect = { 0.0f, 0.0f, 8.0f, 8.0f };
	RenderCommand::DrawUI(command);
	image = framebuffer->ReadColor();
	CHECK(image.GetPixel(1, 1) == Red);
	CHECK(image.GetPixel(6, 1) == Green);
	CHECK(image.GetPixel(1, 6) == Blue);
}
