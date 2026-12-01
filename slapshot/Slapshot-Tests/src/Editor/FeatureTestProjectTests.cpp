// Runs Projects/FeatureTest: a scene that uses every component, the whole Lua API, physics,
// audio, prefabs and Mega Drive modules (assembly + Z80, C, and NHL '94 when SLAPSHOT_NHL94_ROM
// is set). Its script (Scripts/FeatureTest.lua) checks everything from inside the running game
// and leaves the results in Shared.FeatureTest.
#ifdef SS_HAS_EDITOR

#include <doctest/doctest.h>

#include "TestUtils.h"

#include "AgentProtocol.h"
#include "EditorContext.h"

#include "Slapshot/Core/Process.h"
#include "Slapshot/MegaDrive/HostedConsole.h"
#include "Slapshot/MegaDrive/Vdp.h"

#ifdef SS_HAS_NHL94
	#include "NHL94Program.h"
#endif

#include <cstdlib>
#include <set>
#include <sstream>

using namespace Slapshot;
using namespace Slapshot::Tests;
using Json = nlohmann::json;

namespace {

	std::filesystem::path CopyFeatureProject(TempDirectory& directory)
	{
		std::filesystem::path destination = directory / "FeatureTest";
		REQUIRE(FileSystem::Copy(std::filesystem::path(SS_PROJECTS_DIR) / "FeatureTest", destination));
		return destination / "FeatureTest.ssproj";
	}

	std::vector<std::string> Split(const std::string& text, char separator)
	{
		std::vector<std::string> parts;
		std::istringstream stream(text);
		std::string part;
		while (std::getline(stream, part, separator))
		{
			if (!part.empty())
				parts.push_back(part);
		}
		return parts;
	}

	bool HasRom()
	{
		const char* rom = std::getenv("SLAPSHOT_NHL94_ROM");
		return rom && *rom && FileSystem::Exists(rom);
	}

}

TEST_CASE("The feature test project passes every check from inside the running game")
{
	RendererAPI::SetAPI(RendererAPI::API::Software);
	Renderer::Init();
	AudioEngine::Init(AudioBackend::None);
	Input::Reset();
#ifdef SS_HAS_NHL94
	MegaDrive::HostedProgramRegistry::Register(SlapshotNHL94Program());
#endif
	TempDirectory directory;
	std::filesystem::path project = CopyFeatureProject(directory);
	{
		EditorContext context;
		AgentProtocol protocol(context);
		auto call = [&](const std::string& command, const Json& params = Json::object())
		{
			Json reply = protocol.Execute({ { "command", command }, { "params", params } });
			INFO(command << ": " << reply.dump());
			REQUIRE(reply["ok"].get<bool>());
			return reply["result"];
		};

		call("project.open", { { "path", project.string() } });
		CHECK(call("entity.list")["entities"].size() == 14);

		// The NHL '94 console only runs when the user's ROM is available.
		if (HasRom())
			call("component.set", { { "entity", "NHL94 Console" }, { "component", "MegaDrive" }, { "fields", { { "Running", true } } } });

		call("viewport.resize", { { "width", 1280 }, { "height", 720 } });
		call("runtime.play");
		call("runtime.step", { { "frames", 160 } });

		std::string summary = call("lua.execute", { { "code", R"(
			-- Check names can carry error text: keep the separators out of them.
			local function Join(list)
				local clean = {}
				for i, name in ipairs(list) do clean[i] = (string.gsub(name, "[|;]", "/")) end
				return table.concat(clean, ";")
			end
			local r = Shared.FeatureTest
			return tostring(r.done) .. "|" .. r.passed .. "|" .. Join(r.failures) .. "|" .. Join(r.skipped)
		)" } })["output"].get<std::string>();
		std::vector<std::string> fields;
		{
			std::istringstream stream(summary);
			std::string field;
			while (std::getline(stream, field, '|'))
				fields.push_back(field);
		}
		REQUIRE(fields.size() >= 2);
		CHECK(fields[0] == "true");
		int passed = std::stoi(fields[1]);
		std::vector<std::string> failures = fields.size() > 2 ? Split(fields[2], ';') : std::vector<std::string>{};
		std::vector<std::string> skipped = fields.size() > 3 ? Split(fields[3], ';') : std::vector<std::string>{};
		for (const std::string& failure : failures)
			FAIL_CHECK("feature check failed: " << failure);
		for (const std::string& skip : skipped)
			MESSAGE("skipped: " << skip);
		CHECK(passed > 100);
		CHECK(call("script.errors")["errors"].empty());

		// The picture: pixel-perfect 640x360 scaled 2x into the 1280x720 viewport. The assembly
		// console (left) shows its raster split, blue above and red below.
		Json shot = call("viewport.screenshot", { { "path", "feature.png" } });
		auto image = Image::LoadFromFile(shot["path"].get<std::string>());
		REQUIRE(image);
		std::set<uint32_t> colors;
		for (uint32_t y = 0; y < image->Height; y += 4)
			for (uint32_t x = 0; x < image->Width; x += 4)
				colors.insert(image->GetPixel(x, y));
		CHECK(colors.size() > 8);
		CHECK(colors.contains(MegaDrive::Vdp::ColorToRGBA(0x0E00)));
		CHECK(colors.contains(MegaDrive::Vdp::ColorToRGBA(0x000E)));

		call("runtime.stop");
	}
	Project::SetActive(nullptr);
	AssetManager::Clear();
	AudioEngine::Shutdown();
	Renderer::Shutdown();
}

TEST_CASE("The shipped runtime plays the feature test project")
{
	TempDirectory directory;
	std::filesystem::path project = CopyFeatureProject(directory);
	std::filesystem::path screenshot = directory / "runtime.png";
	ProcessResult run = Process::Run(SS_RUNTIME_EXECUTABLE, { "--project", project.string(), "--headless", "--frames", "160", "--screenshot", screenshot.string() });
	INFO(run.Output);
	CHECK(run.ExitCode == 0);
	CHECK(run.Output.find("Feature test:") != std::string::npos);
	CHECK(run.Output.find(" 0 failed") != std::string::npos);
	CHECK(FileSystem::Exists(screenshot));
}

#endif
