#ifdef SS_HAS_EDITOR

#include <doctest/doctest.h>

#include "TestUtils.h"

#include "AgentProtocol.h"
#include "EditorContext.h"
#include "Exporter.h"

#include "Slapshot/Core/Process.h"
#include "Slapshot/MegaDrive/Vdp.h"

using namespace Slapshot;
using namespace Slapshot::Tests;
using Json = nlohmann::json;

namespace {

	Json Call(AgentProtocol& protocol, const std::string& command, const Json& params = Json::object())
	{
		Json reply = protocol.Execute({ { "command", command }, { "params", params } });
		INFO(command << " " << params.dump());
		REQUIRE_MESSAGE(reply["ok"].get<bool>(), reply.value("error", std::string()));
		return reply["result"];
	}

}

TEST_CASE("An exported .app runs on its own: prebuilt Mega Drive module, scripts, sprites")
{
	RendererAPI::SetAPI(RendererAPI::API::Software);
	Renderer::Init();
	AudioEngine::Init(AudioBackend::None);
	TempDirectory directory;
	{
		EditorContext context;
		AgentProtocol protocol(context);

		std::filesystem::path root = directory / "Game";
		Call(protocol, "project.new", { { "directory", root.string() }, { "name", "Exported Game" } });
		std::filesystem::path data = std::filesystem::path(SS_TEST_DATA_DIR) / "MegaDrive";
		for (const char* name : { "TestRom.asm", "TestZ80.z80", "TestRom.ssmd" })
			Call(protocol, "asset.write", { { "path", std::string("md/") + name }, { "text", *FileSystem::ReadText(data / name) } });
		Call(protocol, "asset.write", { { "path", "scripts/check.lua" }, { "text", R"(
			local Script = {}
			function Script:OnUpdate(dt)
				local md = Scene.FindEntityByName("Console"):GetMegaDrive()
				-- Turns the marker white once the console's own frame counter passes 30.
				if md:IsRunning() and md:Read("frames") > 30 then
					self.entity:SetComponent("SpriteRenderer", { Color = { 1, 1, 1, 1 } })
				end
			end
			return Script
		)" } });

		Call(protocol, "entity.create", { { "name", "Camera" }, { "components", { { "Camera", { { "OrthographicSize", 14 } } } } } });
		Call(protocol, "entity.create", { { "name", "Console" }, { "components", {
			{ "Transform", { { "Scale", { 16, 14, 1 } } } }, { "MegaDrive", { { "ModulePath", "md/TestRom.ssmd" } } } } } });
		Call(protocol, "entity.create", { { "name", "Marker" }, { "components", {
			{ "Transform", { { "Translation", { 7, 6, 0 } }, { "Scale", { 2, 2, 1 } } } },
			{ "SpriteRenderer", { { "Color", { 1, 0, 1, 1 } }, { "SortingLayer", 1 } } },
			{ "Script", { { "ScriptPath", "scripts/check.lua" } } } } } });
		Call(protocol, "scene.settings", { { "set", { { "PixelPerfect", true }, { "ReferenceWidth", 160 }, { "ReferenceHeight", 140 } } } });
		Call(protocol, "scene.save");
		Call(protocol, "project.save");

		Json exported = Call(protocol, "export.app", { { "output", (directory / "dist").string() } });
		CHECK(exported["app"].get<std::string>().ends_with("Exported Game.app"));
	}
	AudioEngine::Shutdown();
	Renderer::Shutdown();
	Project::SetActive(nullptr);
	AssetManager::Clear();

	std::filesystem::path app = directory / "dist" / "Exported Game.app" / "Contents";
	CHECK(FileSystem::Exists(app / "Info.plist"));
	CHECK(FileSystem::ReadText(app / "Info.plist")->find("<string>com.slapshot.exportedgame</string>") != std::string::npos);
	CHECK(FileSystem::Exists(app / "MacOS" / "Exported Game"));
	CHECK(FileSystem::Exists(app / "Resources" / "MegaDrive" / "C" / "slapshot_md.h"));
	std::filesystem::path assets = app / "Resources" / "Project" / "Assets";
	CHECK(FileSystem::Exists(app / "Resources" / "Project" / "Exported Game.ssproj"));
	CHECK(FileSystem::Exists(assets / "md" / "TestRom.ssmd.prebuilt.ssmd"));
	CHECK(FileSystem::Exists(assets / "md" / "TestRom.ssmd.rom"));
	CHECK_FALSE(FileSystem::Exists(assets / ".slapshot"));

	// Prove the export does not need the module's sources.
	REQUIRE(FileSystem::Remove(assets / "md" / "TestRom.asm"));
	REQUIRE(FileSystem::Remove(assets / "md" / "TestZ80.z80"));

	std::filesystem::path screenshot = directory / "shot.png";
	ProcessResult run = Process::Run(app / "MacOS" / "Exported Game", { "--headless", "--frames", "90", "--screenshot", screenshot.string() }, directory.GetPath());
	INFO(run.Output);
	REQUIRE(run.Started);
	CHECK(run.ExitCode == 0);

	auto image = Image::LoadFromFile(screenshot);
	REQUIRE(image);
	// Pixel-perfect at 160x140 scaled into the 1280x720 window: 5x (800x700), centred.
	CHECK(image->Width == 1280);
	// The console's picture: blue above its raster split, red below it.
	CHECK(image->GetPixel(640, 100) == MegaDrive::Vdp::ColorToRGBA(0x0E00));
	CHECK(image->GetPixel(640, 600) == MegaDrive::Vdp::ColorToRGBA(0x000E));
	// The script read the module's shared frame counter and turned the marker white.
	bool white = false;
	for (uint32_t y = 10; y < 80 && !white; y++)
		for (uint32_t x = 900; x < 1040 && !white; x++)
			white = image->GetPixel(x, y) == PackRGBA(255, 255, 255);
	CHECK(white);
	// Letterboxing outside the scaled picture.
	CHECK(image->GetPixel(5, 360) == PackRGBA(0, 0, 0));
}

TEST_CASE("Export reports what it cannot do")
{
	RendererAPI::SetAPI(RendererAPI::API::Software);
	Renderer::Init();
	{
		ExportOptions options;
		options.OutputDirectory = std::filesystem::temp_directory_path();
		Project::SetActive(nullptr);
		ExportResult noProject = Exporter::ExportApp(options);
		CHECK_FALSE(noProject.Success);
		CHECK(noProject.Error == "no project is open");

		TempDirectory directory;
		EditorContext context;
		std::string error;
		REQUIRE(context.NewProject(directory / "P", "P", error));
		options.RuntimeExecutable = directory / "missing-runtime";
		CHECK(Exporter::ExportApp(options).Error.find("runtime executable") != std::string::npos);
		options.RuntimeExecutable.clear();
		options.AppName = "bad/name";
		CHECK(Exporter::ExportApp(options).Error.find("path separators") != std::string::npos);

		// A module that does not build stops the export with its first error.
		(void)FileSystem::WriteText(directory / "P/Assets/bad.asm", "\tnot an instruction\n");
		Scene& scene = *context.GetEditorScene();
		scene.CreateEntity("Console").AddComponent<MegaDriveComponent>().ModulePath = "bad.asm";
		REQUIRE(context.SaveScene("", error));
		options.AppName.clear();
		options.OutputDirectory = directory / "out";
		ExportResult failed = Exporter::ExportApp(options);
		CHECK_FALSE(failed.Success);
		CHECK(failed.Error.find("bad.asm:1") != std::string::npos);
		Project::SetActive(nullptr);
	}
	Renderer::Shutdown();
}

TEST_CASE("The runtime refuses to start without a project and reports a bad start scene")
{
	TempDirectory directory;
	ProcessResult noProject = Process::Run(SS_RUNTIME_EXECUTABLE, { "--headless", "--frames", "1" }, directory.GetPath());
	CHECK(noProject.ExitCode == 1);
	CHECK(noProject.Output.find("No project") != std::string::npos);

	directory.Write("P.ssproj", R"({ "Project": { "Name": "P", "StartScene": "missing.sscene", "AssetDirectory": "." } })");
	ProcessResult badScene = Process::Run(SS_RUNTIME_EXECUTABLE, { "--project", (directory / "P.ssproj").string(), "--headless", "--frames", "1" }, directory.GetPath());
	CHECK(badScene.ExitCode == 1);
	CHECK(badScene.Output.find("start scene") != std::string::npos);

	ProcessResult usage = Process::Run(SS_RUNTIME_EXECUTABLE, { "--bogus" });
	CHECK(usage.ExitCode == 64);
}

#endif
