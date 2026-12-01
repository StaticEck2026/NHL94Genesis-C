#include <doctest/doctest.h>

#include "Renderer/RendererTestUtils.h"
#include "TestUtils.h"

#include "Slapshot/Scene/ComponentRegistry.h"
#include "Slapshot/Scene/Entity.h"
#include "Slapshot/Scene/Scene.h"
#include "Slapshot/Scene/SceneSerializer.h"

using namespace Slapshot;
using namespace Slapshot::Tests;

namespace {

	constexpr uint32_t Black = PackRGBA(0, 0, 0);
	constexpr uint32_t Red = PackRGBA(255, 0, 0);
	constexpr uint32_t Green = PackRGBA(0, 255, 0);
	constexpr uint32_t Blue = PackRGBA(0, 0, 255);

	// Adds a camera that shows exactly `width` x `height` world units centred on the origin.
	Entity AddCamera(Scene& scene, uint32_t width, uint32_t height)
	{
		scene.OnViewportResize(width, height);
		Entity camera = scene.CreateEntity("Camera");
		camera.AddComponent<CameraComponent>().Camera.SetOrthographic(static_cast<float>(height), -10.0f, 10.0f);
		return camera;
	}

	Image RenderScene(Scene& scene, uint32_t width, uint32_t height)
	{
		Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(width, height);
		scene.RenderRuntime();
		framebuffer->Unbind();
		return framebuffer->ReadColor();
	}

	Entity AddSquare(Scene& scene, const std::string& name, glm::vec3 position, glm::vec4 color, int32_t layer = 0)
	{
		Entity entity = scene.CreateEntity(name);
		entity.GetComponent<TransformComponent>().Translation = position;
		entity.GetComponent<TransformComponent>().Scale = { 4.0f, 4.0f, 1.0f };
		auto& sprite = entity.AddComponent<SpriteRendererComponent>(color);
		sprite.SortingLayer = layer;
		return entity;
	}

}

TEST_CASE("Entities are created with an id, a name and a transform")
{
	EngineFixture engine;
	Scene scene;

	Entity entity = scene.CreateEntity("Player");
	REQUIRE(entity);
	CHECK(entity.GetName() == "Player");
	CHECK(entity.GetUUID() != 0);
	CHECK(entity.HasComponent<TransformComponent>());
	CHECK(scene.CreateEntity().GetName() == "Entity");

	CHECK(scene.FindEntityByName("Player") == entity);
	CHECK_FALSE(scene.FindEntityByName("Nobody"));
	CHECK(scene.GetEntityByUUID(entity.GetUUID()) == entity);
	CHECK_FALSE(scene.GetEntityByUUID(12345));
	CHECK(scene.GetAllEntities().size() == 2);
}

TEST_CASE("A requested UUID is kept unless it is already in use")
{
	EngineFixture engine;
	Scene scene;

	Entity first = scene.CreateEntityWithUUID(777, "A");
	Entity second = scene.CreateEntityWithUUID(777, "B");
	CHECK(first.GetUUID() == 777);
	CHECK(second.GetUUID() != 777);
	CHECK(scene.GetEntityByUUID(777) == first);
}

TEST_CASE("Destroyed entities disappear and their handles become invalid")
{
	EngineFixture engine;
	Scene scene;

	Entity entity = scene.CreateEntity("Temp");
	UUID uuid = entity.GetUUID();
	scene.DestroyEntity(entity);

	CHECK_FALSE(entity);
	CHECK_FALSE(scene.GetEntityByUUID(uuid));
	CHECK(scene.GetAllEntities().empty());

	// Destroying again, or destroying an entity of another scene, is harmless.
	scene.DestroyEntity(entity);
	Scene other;
	Entity foreign = other.CreateEntity("Foreign");
	scene.DestroyEntity(foreign);
	CHECK(foreign);
}

TEST_CASE("Duplicating an entity copies its components under a new id")
{
	EngineFixture engine;
	Scene scene;

	Entity original = AddSquare(scene, "Box", { 1.0f, 2.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, 3);
	original.AddComponent<Rigidbody2DComponent>().Type = Rigidbody2DComponent::BodyType::Dynamic;

	Entity copy = scene.DuplicateEntity(original);
	REQUIRE(copy);
	CHECK(copy != original);
	CHECK(copy.GetUUID() != original.GetUUID());
	CHECK(copy.GetName() == "Box");
	CHECK(copy.GetComponent<TransformComponent>().Translation == glm::vec3(1.0f, 2.0f, 0.0f));
	CHECK(copy.GetComponent<SpriteRendererComponent>().SortingLayer == 3);
	CHECK(copy.GetComponent<Rigidbody2DComponent>().Type == Rigidbody2DComponent::BodyType::Dynamic);

	// The copy is independent.
	copy.GetComponent<TransformComponent>().Translation.x = 50.0f;
	CHECK(original.GetComponent<TransformComponent>().Translation.x == 1.0f);
}

TEST_CASE("Scene::Copy produces an independent scene with the same entity ids")
{
	EngineFixture engine;
	Ref<Scene> scene = CreateRef<Scene>();
	scene->SetName("Level");
	scene->GetSettings().Gravity = { 0.0f, -20.0f };
	Entity entity = AddSquare(*scene, "Box", { 1.0f, 0.0f, 0.0f }, glm::vec4(1.0f));

	Ref<Scene> copy = Scene::Copy(scene);
	CHECK(copy->GetName() == "Level");
	CHECK(copy->GetSettings().Gravity.y == -20.0f);

	Entity copied = copy->GetEntityByUUID(entity.GetUUID());
	REQUIRE(copied);
	CHECK(copied.GetName() == "Box");
	copied.GetComponent<TransformComponent>().Translation.x = 99.0f;
	CHECK(entity.GetComponent<TransformComponent>().Translation.x == 1.0f);
}

TEST_CASE("The runtime view is drawn through the primary camera")
{
	EngineFixture engine;
	Scene scene;

	SUBCASE("without a camera nothing is drawn")
	{
		AddSquare(scene, "Box", { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		CHECK(RenderScene(scene, 16, 16).GetPixel(8, 8) == Black);
	}

	SUBCASE("a sprite at the origin appears in the middle of the view")
	{
		AddCamera(scene, 16, 16);
		AddSquare(scene, "Box", { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		Image image = RenderScene(scene, 16, 16);
		CHECK(image.GetPixel(8, 8) == Red);
		CHECK(image.GetPixel(6, 6) == Red);
		CHECK(image.GetPixel(9, 9) == Red);
		CHECK(image.GetPixel(5, 8) == Black);
		CHECK(image.GetPixel(10, 8) == Black);
	}

	SUBCASE("moving the camera moves the view the other way")
	{
		Entity camera = AddCamera(scene, 16, 16);
		camera.GetComponent<TransformComponent>().Translation = { 4.0f, 0.0f, 0.0f };
		AddSquare(scene, "Box", { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		Image image = RenderScene(scene, 16, 16);
		CHECK(image.GetPixel(4, 8) == Red);
		CHECK(image.GetPixel(8, 8) == Black);
	}

	SUBCASE("a non-primary camera is ignored")
	{
		Entity camera = AddCamera(scene, 16, 16);
		camera.GetComponent<CameraComponent>().Primary = false;
		AddSquare(scene, "Box", { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		CHECK_FALSE(scene.GetPrimaryCameraEntity());
		CHECK(RenderScene(scene, 16, 16).GetPixel(8, 8) == Black);
	}
}

TEST_CASE("Sorting layers decide draw order, then depth, then creation order")
{
	EngineFixture engine;
	Scene scene;
	AddCamera(scene, 16, 16);

	SUBCASE("a higher layer draws on top even when created first")
	{
		AddSquare(scene, "Top", { 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 1.0f }, 5);
		AddSquare(scene, "Bottom", { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, 1);
		CHECK(RenderScene(scene, 16, 16).GetPixel(8, 8) == Green);
	}

	SUBCASE("within a layer, larger z draws on top")
	{
		AddSquare(scene, "Near", { 0.0f, 0.0f, 0.5f }, { 0.0f, 0.0f, 1.0f, 1.0f });
		AddSquare(scene, "Far", { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		CHECK(RenderScene(scene, 16, 16).GetPixel(8, 8) == Blue);
	}

	SUBCASE("otherwise later entities draw on top")
	{
		AddSquare(scene, "First", { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		AddSquare(scene, "Second", { 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 1.0f });
		CHECK(RenderScene(scene, 16, 16).GetPixel(8, 8) == Green);
	}

	SUBCASE("circles and sprites interleave correctly across layers")
	{
		AddSquare(scene, "Under", { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, 0);
		Entity circle = scene.CreateEntity("Circle");
		circle.GetComponent<TransformComponent>().Scale = { 8.0f, 8.0f, 1.0f };
		auto& renderer = circle.AddComponent<CircleRendererComponent>();
		renderer.Color = { 0.0f, 1.0f, 0.0f, 1.0f };
		renderer.SortingLayer = 1;
		Entity over = AddSquare(scene, "Over", { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 1.0f }, 2);
		over.GetComponent<TransformComponent>().Scale = { 2.0f, 2.0f, 1.0f };

		Image image = RenderScene(scene, 16, 16);
		CHECK(image.GetPixel(8, 8) == Blue);   // small square on top
		CHECK(image.GetPixel(6, 8) == Green);  // circle over the red square
		CHECK(image.GetPixel(8, 5) == Green);  // circle outside the red square
	}
}

TEST_CASE("Sprites draw textures, source rectangles and text")
{
	EngineFixture engine;
	Scene scene;
	AddCamera(scene, 8, 8);

	Image sheet(4, 2);
	sheet.Fill(Red);
	for (uint32_t y = 0; y < 2; y++)
		for (uint32_t x = 2; x < 4; x++)
			sheet.SetPixel(x, y, Green);
	REQUIRE(sheet.SavePNG(engine.Assets / "sheet.png"));

	Entity entity = scene.CreateEntity("Sprite");
	entity.GetComponent<TransformComponent>().Scale = { 8.0f, 8.0f, 1.0f };
	auto& sprite = entity.AddComponent<SpriteRendererComponent>();
	sprite.TexturePath = "sheet.png";

	Image whole = RenderScene(scene, 8, 8);
	CHECK(whole.GetPixel(1, 4) == Red);
	CHECK(whole.GetPixel(6, 4) == Green);

	// Only the right half of the sheet.
	entity.GetComponent<SpriteRendererComponent>().SourceRect = { 2.0f, 0.0f, 2.0f, 2.0f };
	Image half = RenderScene(scene, 8, 8);
	CHECK(half.GetPixel(1, 4) == Green);
	CHECK(half.GetPixel(6, 4) == Green);

	SUBCASE("a missing texture draws the plain colour and does not crash")
	{
		QuietLog quiet;
		Entity broken = scene.CreateEntity("Broken");
		broken.GetComponent<TransformComponent>().Scale = { 2.0f, 2.0f, 1.0f };
		auto& brokenSprite = broken.AddComponent<SpriteRendererComponent>(glm::vec4(0.0f, 0.0f, 1.0f, 1.0f));
		brokenSprite.TexturePath = "missing.png";
		brokenSprite.SortingLayer = 1;
		CHECK(RenderScene(scene, 8, 8).GetPixel(4, 4) == Blue);
		CHECK_FALSE(scene.ResolveAssets(broken));
	}

	SUBCASE("text entities draw glyph pixels")
	{
		Entity text = scene.CreateEntity("Text");
		text.GetComponent<TransformComponent>().Translation = { -4.0f, 4.0f, 0.0f };
		text.GetComponent<TransformComponent>().Scale = { 8.0f, 8.0f, 1.0f };
		auto& component = text.AddComponent<TextComponent>("W");
		component.Color = { 0.0f, 0.0f, 1.0f, 1.0f };
		component.SortingLayer = 2;

		Image image = RenderScene(scene, 8, 8);
		uint32_t bluePixels = 0;
		for (uint32_t y = 0; y < 8; y++)
			for (uint32_t x = 0; x < 8; x++)
				bluePixels += image.GetPixel(x, y) == Blue;
		CHECK(bluePixels > 0);
	}
}

TEST_CASE("Palette-indexed sprites follow palette changes")
{
	EngineFixture engine;
	Scene scene;
	AddCamera(scene, 4, 4);

	Image art(1, 1, PackRGBA(200, 10, 10));
	REQUIRE(art.SavePNG(engine.Assets / "art.png"));
	engine.Assets.Write("colors.sspal", R"({ "Rows": [ ["#00000000", "#C80A0A"], ["#00000000", "#0000FF"] ] })");

	Entity entity = scene.CreateEntity("Indexed");
	entity.GetComponent<TransformComponent>().Scale = { 4.0f, 4.0f, 1.0f };
	auto& sprite = entity.AddComponent<SpriteRendererComponent>();
	sprite.TexturePath = "art.png";
	sprite.PalettePath = "colors.sspal";

	CHECK(RenderScene(scene, 4, 4).GetPixel(2, 2) == PackRGBA(200, 10, 10));

	// Same image, other palette row.
	entity.GetComponent<SpriteRendererComponent>().PaletteRow = 1;
	CHECK(RenderScene(scene, 4, 4).GetPixel(2, 2) == Blue);

	// Recolouring the palette recolours the sprite.
	entity.GetComponent<SpriteRendererComponent>().PaletteAsset->SetColor(1, 1, Green);
	CHECK(RenderScene(scene, 4, 4).GetPixel(2, 2) == Green);
}

TEST_CASE("Sprite animators step through frames by time")
{
	EngineFixture engine;
	Scene scene;

	Entity entity = scene.CreateEntity("Animated");
	entity.AddComponent<SpriteRendererComponent>();
	auto& animator = entity.AddComponent<SpriteAnimatorComponent>();
	animator.AddFromGrid("walk", 0, 0, 3, { 16.0f, 16.0f }, 0.1f, true);
	animator.AddFromGrid("die", 0, 1, 2, { 16.0f, 16.0f }, 0.1f, false);

	scene.OnRuntimeStart();
	auto rectX = [&] { return entity.GetComponent<SpriteRendererComponent>().SourceRect.x; };

	scene.UpdateRuntime(0.05f);
	CHECK(rectX() == 0.0f);
	scene.UpdateRuntime(0.06f);
	CHECK(rectX() == 16.0f);
	scene.UpdateRuntime(0.1f);
	CHECK(rectX() == 32.0f);
	scene.UpdateRuntime(0.1f);
	CHECK(rectX() == 0.0f); // looped

	// One long frame skips ahead by the right number of animation frames.
	scene.UpdateRuntime(0.2f);
	CHECK(rectX() == 32.0f);

	SUBCASE("a non-looping animation stops on its last frame")
	{
		REQUIRE(entity.GetComponent<SpriteAnimatorComponent>().Play("die"));
		scene.UpdateRuntime(1.0f);
		auto& state = entity.GetComponent<SpriteAnimatorComponent>();
		CHECK(state.Finished);
		CHECK(state.CurrentFrame == 1);
		CHECK(entity.GetComponent<SpriteRendererComponent>().SourceRect.y == 16.0f);
	}

	SUBCASE("pausing and speed")
	{
		auto& state = entity.GetComponent<SpriteAnimatorComponent>();
		state.Play("walk");
		state.Speed = 2.0f;
		scene.UpdateRuntime(0.05f);
		CHECK(rectX() == 16.0f);
		entity.GetComponent<SpriteAnimatorComponent>().Playing = false;
		scene.UpdateRuntime(1.0f);
		CHECK(rectX() == 16.0f);
	}

	SUBCASE("unknown animations and bad indices are ignored")
	{
		auto& state = entity.GetComponent<SpriteAnimatorComponent>();
		CHECK_FALSE(state.Play("fly"));
		state.CurrentAnimation = 99;
		scene.UpdateRuntime(0.1f);
		state.CurrentAnimation = -1;
		scene.UpdateRuntime(0.1f);
	}

	scene.OnRuntimeStop();
}

TEST_CASE("Tilemaps draw layers with scrolling, wrapping, flips and priority")
{
	EngineFixture engine;
	Scene scene;
	// View of 8x8 world units; one tile is 2x2 pixels and 2 pixels per unit, so one unit per tile.
	Entity camera = AddCamera(scene, 8, 8);
	camera.GetComponent<TransformComponent>().Translation = { 4.0f, -4.0f, 0.0f };

	// Tileset: tile 0 red, tile 1 green, tile 2 left half blue / right half red.
	Image tileset(6, 2);
	for (uint32_t y = 0; y < 2; y++)
	{
		tileset.SetPixel(0, y, Red); tileset.SetPixel(1, y, Red);
		tileset.SetPixel(2, y, Green); tileset.SetPixel(3, y, Green);
		tileset.SetPixel(4, y, Blue); tileset.SetPixel(5, y, Red);
	}
	REQUIRE(tileset.SavePNG(engine.Assets / "tiles.png"));

	Entity map = scene.CreateEntity("Map");
	auto& tilemap = map.AddComponent<TilemapComponent>();
	tilemap.TilesetPath = "tiles.png";
	tilemap.TileWidth = 2;
	tilemap.TileHeight = 2;
	tilemap.PixelsPerUnit = 2.0f;
	tilemap.Layers.emplace_back();
	tilemap.Layers[0].Resize(8, 8);
	tilemap.Layers[0].SetTile(0, 0, Tile::Make(0));
	tilemap.Layers[0].SetTile(1, 0, Tile::Make(1));
	tilemap.Layers[0].SetTile(7, 7, Tile::Make(1));
	tilemap.Layers[0].SetTile(3, 3, Tile::Make(2));

	auto layer = [&]() -> TilemapLayer& { return map.GetComponent<TilemapComponent>().Layers[0]; };

	Image image = RenderScene(scene, 8, 8);
	CHECK(image.GetPixel(0, 0) == Red);
	CHECK(image.GetPixel(1, 0) == Green);
	CHECK(image.GetPixel(2, 0) == Black);
	CHECK(image.GetPixel(7, 7) == Green);
	CHECK(image.GetPixel(0, 1) == Black);

	SUBCASE("scrolling shifts the layer and empties what scrolls in")
	{
		layer().Scroll = { 2.0f, 0.0f }; // one tile to the left
		Image scrolled = RenderScene(scene, 8, 8);
		CHECK(scrolled.GetPixel(0, 0) == Green);
		CHECK(scrolled.GetPixel(1, 0) == Black);
		CHECK(scrolled.GetPixel(7, 0) == Black);
	}

	SUBCASE("a wrapping layer repeats")
	{
		layer().Wrap = true;
		layer().Scroll = { 2.0f, 0.0f };
		Image wrapped = RenderScene(scene, 8, 8);
		CHECK(wrapped.GetPixel(0, 0) == Green);
		CHECK(wrapped.GetPixel(7, 0) == Red); // column 0 came around

		layer().Scroll = { -2.0f, -2.0f };
		Image negative = RenderScene(scene, 8, 8);
		CHECK(negative.GetPixel(0, 0) == Green); // cell (7, 7)
		CHECK(negative.GetPixel(1, 1) == Red);   // cell (0, 0)
	}

	SUBCASE("flipped tiles are mirrored")
	{
		// At two pixels per unit one pixel is half a tile here, so zoom in on tile (3, 3).
		camera.GetComponent<CameraComponent>().Camera.SetOrthographicSize(1.0f);
		camera.GetComponent<TransformComponent>().Translation = { 3.5f, -3.5f, 0.0f };
		Image normal = RenderScene(scene, 8, 8);
		CHECK(normal.GetPixel(1, 4) == Blue);
		CHECK(normal.GetPixel(6, 4) == Red);

		layer().SetTile(3, 3, Tile::Make(2, true));
		Image flipped = RenderScene(scene, 8, 8);
		CHECK(flipped.GetPixel(1, 4) == Red);
		CHECK(flipped.GetPixel(6, 4) == Blue);
	}

	SUBCASE("priority tiles draw on their own sorting layer, above sprites between the two")
	{
		layer().HighPrioritySortingLayer = 10;
		layer().SetTile(1, 0, Tile::Make(1, false, false, true));

		// A blue sprite on layer 5 covering the top-left 2x1 tiles.
		Entity sprite = AddSquare(scene, "Sprite", { 1.0f, -0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f, 1.0f }, 5);
		sprite.GetComponent<TransformComponent>().Scale = { 2.0f, 1.0f, 1.0f };

		Image prioritized = RenderScene(scene, 8, 8);
		CHECK(prioritized.GetPixel(0, 0) == Blue);  // low-priority tile is under the sprite
		CHECK(prioritized.GetPixel(1, 0) == Green); // high-priority tile is over it
	}

	SUBCASE("hidden layers, bad tile numbers and broken layers draw nothing")
	{
		layer().SetTile(2, 0, Tile::Make(500));
		CHECK(RenderScene(scene, 8, 8).GetPixel(2, 0) == Black);

		layer().Visible = false;
		CHECK(RenderScene(scene, 8, 8).GetPixel(0, 0) == Black);

		layer().Visible = true;
		layer().Tiles.resize(3); // inconsistent with Width x Height
		CHECK(RenderScene(scene, 8, 8).GetPixel(0, 0) == Black);
	}
}

TEST_CASE("Pausing stops updates until frames are stepped")
{
	EngineFixture engine;
	Scene scene;
	scene.OnRuntimeStart();

	scene.UpdateRuntime(0.5f);
	CHECK(scene.GetTime() == doctest::Approx(0.5f));
	CHECK(scene.GetFrameCount() == 1);

	scene.SetPaused(true);
	scene.UpdateRuntime(0.5f);
	CHECK(scene.GetFrameCount() == 1);

	scene.Step(2);
	scene.UpdateRuntime(0.25f);
	scene.UpdateRuntime(0.25f);
	scene.UpdateRuntime(0.25f);
	CHECK(scene.GetFrameCount() == 3);
	CHECK(scene.GetTime() == doctest::Approx(1.0f));

	scene.SetPaused(false);
	scene.UpdateRuntime(0.5f);
	CHECK(scene.GetFrameCount() == 4);

	scene.OnRuntimeStop();
	CHECK_FALSE(scene.IsRunning());
	// Updating a stopped scene does nothing.
	scene.UpdateRuntime(0.5f);
	CHECK(scene.GetFrameCount() == 4);
}

TEST_CASE("Scenes survive a save and load round trip with every component")
{
	EngineFixture engine;
	Ref<Scene> scene = CreateRef<Scene>();
	scene->SetName("Everything");
	SceneSettings& settings = scene->GetSettings();
	settings.ClearColor = { 0.2f, 0.4f, 0.6f, 1.0f };
	settings.Gravity = { 1.0f, -3.0f };
	settings.PixelPerfect = true;
	settings.ReferenceWidth = 256;
	settings.ReferenceHeight = 192;
	settings.Scale = ScaleMode::Fit;
	settings.PixelAspectRatio = 1.25f;
	settings.PostProcess.CRTEnabled = true;
	settings.PostProcess.BloomIntensity = 0.75f;

	Entity entity = scene->CreateEntity("All");
	auto& transform = entity.GetComponent<TransformComponent>();
	transform.Translation = { 1.0f, 2.0f, 3.0f };
	transform.Rotation = { 0.0f, 0.0f, 0.5f };
	transform.Scale = { 2.0f, 3.0f, 1.0f };

	auto& sprite = entity.AddComponent<SpriteRendererComponent>(glm::vec4(0.1f, 0.2f, 0.3f, 0.4f));
	sprite.TexturePath = "a.png";
	sprite.TilingFactor = 2.0f;
	sprite.SourceRect = { 1.0f, 2.0f, 3.0f, 4.0f };
	sprite.FlipX = true;
	sprite.SortingLayer = -4;
	sprite.Filter = TextureFilter::Linear;
	sprite.PalettePath = "p.sspal";
	sprite.PaletteRow = 2;

	auto& animator = entity.AddComponent<SpriteAnimatorComponent>();
	animator.AddFromGrid("run", 1, 2, 3, { 8.0f, 8.0f }, 0.25f, false);
	animator.Speed = 1.5f;

	auto& circle = entity.AddComponent<CircleRendererComponent>();
	circle.Thickness = 0.3f;
	circle.SortingLayer = 7;

	entity.AddComponent<TextComponent>("Hello\nWorld").SortingLayer = 9;

	auto& camera = entity.AddComponent<CameraComponent>();
	camera.Camera.SetOrthographic(12.0f, -5.0f, 5.0f);
	camera.Primary = false;
	camera.FixedAspectRatio = true;

	auto& tilemap = entity.AddComponent<TilemapComponent>();
	tilemap.TilesetPath = "tiles.png";
	tilemap.TileWidth = 16;
	tilemap.PixelsPerUnit = 16.0f;
	tilemap.Layers.emplace_back();
	tilemap.Layers[0].Name = "Ground";
	tilemap.Layers[0].Resize(3, 2);
	tilemap.Layers[0].SetTile(2, 1, Tile::Make(5, true, false, true, 3));
	tilemap.Layers[0].Scroll = { 4.0f, 8.0f };
	tilemap.Layers[0].Wrap = true;
	tilemap.Layers[0].HighPrioritySortingLayer = 6;

	auto& body = entity.AddComponent<Rigidbody2DComponent>();
	body.Type = Rigidbody2DComponent::BodyType::Kinematic;
	body.FixedRotation = true;
	body.GravityScale = 0.5f;
	auto& box = entity.AddComponent<BoxCollider2DComponent>();
	box.Size = { 0.25f, 0.75f };
	box.IsSensor = true;
	entity.AddComponent<CircleCollider2DComponent>().Radius = 0.125f;
	entity.AddComponent<ScriptComponent>("scripts/a.lua");
	auto& audio = entity.AddComponent<AudioSourceComponent>();
	audio.ClipPath = "a.wav";
	audio.Volume = 0.5f;
	audio.Loop = true;
	auto& megaDrive = entity.AddComponent<MegaDriveComponent>();
	megaDrive.ModulePath = "game.ssmd";
	megaDrive.PAL = true;
	megaDrive.MirrorPalettePath = "md.sspal";

	std::filesystem::path file = engine.Assets / "everything.sscene";
	REQUIRE(SceneSerializer(scene).Serialize(file));

	Ref<Scene> loaded = CreateRef<Scene>();
	SceneSerializer loader(loaded);
	REQUIRE_MESSAGE(loader.Deserialize(file), loader.GetError());

	CHECK(loaded->GetName() == "Everything");
	CHECK(loaded->GetSettings().Gravity == glm::vec2(1.0f, -3.0f));
	CHECK(loaded->GetSettings().PixelPerfect);
	CHECK(loaded->GetSettings().ReferenceWidth == 256);
	CHECK(loaded->GetSettings().Scale == ScaleMode::Fit);
	CHECK(loaded->GetSettings().PixelAspectRatio == 1.25f);
	CHECK(loaded->GetSettings().PostProcess == settings.PostProcess);

	Entity copy = loaded->GetEntityByUUID(entity.GetUUID());
	REQUIRE(copy);
	CHECK(copy.GetName() == "All");

	// The strongest check: serializing the loaded scene gives exactly the same document.
	CHECK(SceneSerializer(loaded).SerializeToJson() == SceneSerializer(scene).SerializeToJson());

	// And a few direct spot checks.
	CHECK(copy.GetComponent<TransformComponent>().Scale == glm::vec3(2.0f, 3.0f, 1.0f));
	CHECK(copy.GetComponent<SpriteRendererComponent>().Filter == TextureFilter::Linear);
	CHECK(copy.GetComponent<SpriteAnimatorComponent>().Animations[0].Frames.size() == 3);
	CHECK(copy.GetComponent<CameraComponent>().Camera.GetOrthographicSize() == 12.0f);
	CHECK(copy.GetComponent<TilemapComponent>().Layers[0].GetTile(2, 1) == Tile::Make(5, true, false, true, 3));
	CHECK(copy.GetComponent<Rigidbody2DComponent>().Type == Rigidbody2DComponent::BodyType::Kinematic);
	CHECK(copy.GetComponent<MegaDriveComponent>().PAL);

	for (const ComponentInfo& info : ComponentRegistry::GetAll())
		CHECK_MESSAGE(info.Has(copy), info.Name);
}

TEST_CASE("Malformed scene files are rejected with a message instead of crashing")
{
	EngineFixture engine;

	auto load = [&](const std::string& text)
	{
		engine.Assets.Write("bad.sscene", text);
		Ref<Scene> scene = CreateRef<Scene>();
		SceneSerializer serializer(scene);
		bool ok = serializer.Deserialize(engine.Assets / "bad.sscene");
		if (!ok)
			CHECK_FALSE(serializer.GetError().empty());
		return ok;
	};

	CHECK_FALSE(load("this is not json"));
	CHECK_FALSE(load("[1, 2, 3]"));
	CHECK_FALSE(load(R"({ "NoScene": true })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Version": 999 })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": 5 })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ 5 ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Entity": "abc" } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Name": 3 } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Components": { "Bogus": {} } } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Components": { "Transform": { "Scale": [1, 2] } } } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Components": { "Transform": { "Translation": ["a", 0, 0] } } } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Components": { "SpriteRenderer": { "Filter": "Blurry" } } } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Components": { "SpriteRenderer": { "PaletteRow": -1 } } } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Components": { "Rigidbody2D": { "BodyType": "Wobbly" } } } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Components": { "Camera": { "OrthographicSize": 0 } } } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Components": { "Tilemap": { "Layers": [ { "Width": 2, "Height": 2, "Tiles": [1] } ] } } } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Components": { "Tilemap": { "Layers": [ { "Width": 100000, "Height": 100000 } ] } } } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Components": { "Tilemap": { "TileWidth": 0 } } } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Entities": [ { "Components": { "SpriteAnimator": { "Animations": [ { "Frames": [ { "Duration": 0 } ] } ] } } } ] })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Settings": { "ScaleMode": "Huge" } })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Settings": { "ReferenceWidth": 0 } })"));
	CHECK_FALSE(load(R"({ "Scene": "X", "Settings": { "Gravity": [1] } })"));

	// Missing optional parts are fine.
	CHECK(load(R"({ "Scene": "X" })"));
	CHECK(load(R"({ "Scene": "X", "Entities": [ { "Name": "Bare" } ] })"));

	Ref<Scene> scene = CreateRef<Scene>();
	SceneSerializer serializer(scene);
	CHECK_FALSE(serializer.Deserialize(engine.Assets / "does-not-exist.sscene"));
}

TEST_CASE("A failed component patch leaves the component unchanged")
{
	EngineFixture engine;
	Scene scene;
	Entity entity = scene.CreateEntity("E");
	entity.GetComponent<TransformComponent>().Translation = { 1.0f, 2.0f, 3.0f };

	const ComponentInfo* transform = ComponentRegistry::Find("Transform");
	REQUIRE(transform);

	std::string error;
	// The first field is valid, the second is not: neither may be applied.
	CHECK_FALSE(transform->Deserialize(entity, nlohmann::json::parse(R"({ "Translation": [9, 9, 9], "Scale": "big" })"), error));
	CHECK(error.find("Transform.Scale") != std::string::npos);
	CHECK(entity.GetComponent<TransformComponent>().Translation == glm::vec3(1.0f, 2.0f, 3.0f));

	// A partial patch changes only what it names.
	CHECK(transform->Deserialize(entity, nlohmann::json::parse(R"({ "Scale": [2, 2, 1] })"), error));
	CHECK(entity.GetComponent<TransformComponent>().Translation == glm::vec3(1.0f, 2.0f, 3.0f));
	CHECK(entity.GetComponent<TransformComponent>().Scale == glm::vec3(2.0f, 2.0f, 1.0f));

	CHECK(ComponentRegistry::Find("NoSuchComponent") == nullptr);
}

TEST_CASE("Prefabs are saved from an entity and instantiated with a fresh id")
{
	EngineFixture engine;
	Scene scene;

	Entity original = AddSquare(scene, "Coin", { 5.0f, 5.0f, 0.0f }, { 1.0f, 1.0f, 0.0f, 1.0f }, 2);
	REQUIRE(SceneSerializer::SavePrefab(original, engine.Assets / "coin.ssprefab"));

	Entity first = scene.InstantiatePrefab("coin.ssprefab", { 1.0f, 2.0f, 0.0f });
	Entity second = scene.InstantiatePrefab("coin.ssprefab", { 3.0f, 4.0f, 0.0f });
	REQUIRE(first);
	REQUIRE(second);
	CHECK(first.GetUUID() != original.GetUUID());
	CHECK(first.GetUUID() != second.GetUUID());
	CHECK(first.GetName() == "Coin");
	CHECK(first.GetComponent<TransformComponent>().Translation == glm::vec3(1.0f, 2.0f, 0.0f));
	CHECK(second.GetComponent<SpriteRendererComponent>().SortingLayer == 2);

	QuietLog quiet;
	CHECK_FALSE(scene.InstantiatePrefab("missing.ssprefab", glm::vec3(0.0f)));
	engine.Assets.Write("broken.ssprefab", "{ \"Prefab\": { \"Components\": { \"Nope\": {} } } }");
	CHECK_FALSE(scene.InstantiatePrefab("broken.ssprefab", glm::vec3(0.0f)));
	engine.Assets.Write("garbage.ssprefab", "]]]");
	CHECK_FALSE(scene.InstantiatePrefab("garbage.ssprefab", glm::vec3(0.0f)));
	CHECK(scene.GetAllEntities().size() == 3);
}

TEST_CASE("Integers too large for 64-bit signed are rejected, not wrapped")
{
	EngineFixture engine;
	Scene scene;
	Entity entity = scene.CreateEntity("E");
	entity.AddComponent<SpriteRendererComponent>();
	const ComponentInfo* sprite = ComponentRegistry::Find("SpriteRenderer");
	REQUIRE(sprite);

	std::string error;
	// 2^64 - 1 would read back as -1, which is a valid sorting layer.
	CHECK_FALSE(sprite->Deserialize(entity, nlohmann::json::parse(R"({ "SortingLayer": 18446744073709551615 })"), error));
	CHECK(entity.GetComponent<SpriteRendererComponent>().SortingLayer == 0);
}

TEST_CASE("Non-negative integers are accepted whether JSON stores them signed or unsigned")
{
	EngineFixture engine;
	Ref<Scene> scene = CreateRef<Scene>();
	SceneSerializer serializer(scene);
	// Built in code: signed integers.
	nlohmann::json json = { { "Scene", "S" }, { "Version", 1 }, { "Settings", { { "ReferenceWidth", 256 }, { "ReferenceHeight", 192 } } },
		{ "Entities", nlohmann::json::array({ { { "Entity", 77 }, { "Components", { { "Tilemap", { { "Layers", nlohmann::json::array({ { { "Width", 2 }, { "Height", 1 }, { "Tiles", { 1, 2 } } } }) } } } } } } }) } };
	REQUIRE_MESSAGE(serializer.DeserializeFromJson(json), serializer.GetError());
	CHECK(scene->GetSettings().ReferenceWidth == 256);
	CHECK(scene->GetEntityByUUID(77));

	json["Settings"]["ReferenceWidth"] = -5;
	CHECK_FALSE(SceneSerializer(CreateRef<Scene>()).DeserializeFromJson(json));
}
