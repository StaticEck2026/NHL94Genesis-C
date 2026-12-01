#include <doctest/doctest.h>

#include "TestUtils.h"

#include "Slapshot/Project/AssetManager.h"
#include "Slapshot/Project/Project.h"

using namespace Slapshot;
using namespace Slapshot::Tests;

TEST_CASE("Projects save, load and resolve their asset directory")
{
	TempDirectory directory;
	Ref<Project> project = Project::New(directory.GetPath(), "Game");
	project->GetConfig().StartScene = "Scenes/Main.sscene";
	project->GetConfig().WindowWidth = 960;
	project->GetConfig().VSync = false;
	REQUIRE(Project::SaveActive(directory / "Game.ssproj"));

	Project::SetActive(nullptr);
	Ref<Project> loaded = Project::Load(directory / "Game.ssproj");
	REQUIRE(loaded);
	CHECK(Project::GetActive() == loaded);
	CHECK(loaded->GetConfig().Name == "Game");
	CHECK(loaded->GetConfig().StartScene == "Scenes/Main.sscene");
	CHECK(loaded->GetConfig().WindowWidth == 960);
	CHECK_FALSE(loaded->GetConfig().VSync);
	CHECK(Project::GetAssetDirectory() == std::filesystem::absolute(directory.GetPath()) / "Assets");
	CHECK(Project::GetAssetFileSystemPath("a.png") == Project::GetAssetDirectory() / "a.png");

	QuietLog quiet;
	directory.Write("escape.ssproj", R"({ "Project": { "AssetDirectory": "../../etc" } })");
	directory.Write("absolute.ssproj", R"({ "Project": { "AssetDirectory": "/etc" } })");
	directory.Write("garbage.ssproj", "nope");
	directory.Write("wrong.ssproj", R"({ "Scene": "x" })");
	for (const char* name : { "escape.ssproj", "absolute.ssproj", "garbage.ssproj", "wrong.ssproj", "missing.ssproj" })
	{
		CHECK_MESSAGE(Project::Load(directory / name) == nullptr, name);
		// A failed load leaves the previous project active.
		CHECK(Project::GetActive() == loaded);
	}

	// Out-of-range window sizes are clamped.
	directory.Write("huge.ssproj", R"({ "Project": { "WindowWidth": 999999, "WindowHeight": 1 } })");
	Ref<Project> huge = Project::Load(directory / "huge.ssproj");
	REQUIRE(huge);
	CHECK(huge->GetConfig().WindowWidth == 16384);
	CHECK(huge->GetConfig().WindowHeight == 64);
	Project::SetActive(nullptr);
}

TEST_CASE("The asset manager caches, invalidates and refuses paths outside the assets")
{
	EngineFixture engine;
	QuietLog quiet;

	REQUIRE(Image(2, 2, PackRGBA(1, 2, 3)).SavePNG(engine.Assets / "img/a.png"));
	Ref<Texture2D> first = AssetManager::GetTexture("img/a.png");
	REQUIRE(first);
	CHECK(AssetManager::GetTexture("img/a.png") == first);
	// Filtering is part of the identity.
	CHECK(AssetManager::GetTexture("img/a.png", TextureFilter::Linear) != first);

	AssetManager::Invalidate("img/a.png");
	CHECK(AssetManager::GetTexture("img/a.png") != first);

	CHECK(AssetManager::GetTexture("missing.png") == nullptr);
	// A failure is remembered until invalidated, then retried.
	REQUIRE(Image(1, 1).SavePNG(engine.Assets / "missing.png"));
	CHECK(AssetManager::GetTexture("missing.png") == nullptr);
	AssetManager::Invalidate("missing.png");
	CHECK(AssetManager::GetTexture("missing.png") != nullptr);

	CHECK_FALSE(AssetManager::ResolvePath("../outside.png"));
	CHECK_FALSE(AssetManager::ResolvePath("img/../../outside.png"));
	CHECK_FALSE(AssetManager::ResolvePath(""));
	CHECK(AssetManager::ResolvePath("img/a.png"));
	CHECK(AssetManager::ReadText("../x.txt") == std::nullopt);

	CHECK(AssetManager::MakeAssetPath(engine.Assets / "img/a.png") == "img/a.png");
	TempDirectory outside;
	CHECK_FALSE(AssetManager::MakeAssetPath(outside / "a.png"));

	engine.Assets.Write("p.sspal", R"({ "Rows": [ ["#00000000", "#010203"] ] })");
	Ref<Palette> palette = AssetManager::GetPalette("p.sspal");
	REQUIRE(palette);
	Ref<Texture2D> indexed = AssetManager::GetIndexedTexture("img/a.png", palette, 0);
	REQUIRE(indexed);
	CHECK(indexed->GetSpecification().Format == ImageFormat::R8);
	CHECK(AssetManager::GetIndexedTexture("img/a.png", nullptr, 0) == nullptr);
	CHECK(AssetManager::GetAudioClip("none.wav") == nullptr);
}
