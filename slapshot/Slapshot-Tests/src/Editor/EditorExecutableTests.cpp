#ifdef SS_EDITOR_EXECUTABLE

#include <doctest/doctest.h>

#include "TestUtils.h"

#include "Slapshot/Core/Process.h"

#include <nlohmann/json.hpp>

#include <set>
#include <sstream>

using namespace Slapshot;
using namespace Slapshot::Tests;

namespace {

	std::string Quote(const std::string& text)
	{
		std::string quoted = "'";
		for (char c : text)
			quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
		return quoted + "'";
	}

}

TEST_CASE("The editor runs headless and draws its interface")
{
	TempDirectory directory;
	std::filesystem::path screenshot = directory / "editor.png";
	ProcessResult run = Process::Run(SS_EDITOR_EXECUTABLE, { "--headless", "--frames", "3", "--size", "1024x640", "--screenshot", screenshot.string() });
	INFO(run.Output);
	REQUIRE(run.ExitCode == 0);

	auto image = Image::LoadFromFile(screenshot);
	REQUIRE(image);
	CHECK(image->Width == 1024);
	CHECK(image->Height == 640);
	// Panels, text and widgets make many distinct colours; an empty frame would have one or two.
	std::set<uint32_t> colors;
	for (uint32_t y = 0; y < image->Height; y += 3)
		for (uint32_t x = 0; x < image->Width; x += 3)
			colors.insert(image->GetPixel(x, y));
	CHECK(colors.size() > 20);
}

TEST_CASE("The editor serves the agent protocol on standard input and output")
{
	TempDirectory directory;
	std::string requests =
		R"({"id": 1, "command": "project.new", "params": {"directory": ")" + (directory / "P").string() + R"(", "name": "P"}})" "\n"
		R"({"id": 2, "command": "entity.create", "params": {"name": "Box", "components": {"SpriteRenderer": {}}}})" "\n"
		R"({"id": 3, "command": "editor.screenshot", "params": {"path": ")" + (directory / "ui.png").string() + R"("}})" "\n"
		R"({"id": 4, "command": "editor.quit"})" "\n";
	(void)FileSystem::WriteText(directory / "requests.jsonl", requests);

	// Replies on standard output, logs on standard error (dropped here).
	std::string command = std::string(Quote(SS_EDITOR_EXECUTABLE)) + " --headless --agent < " + Quote((directory / "requests.jsonl").string()) + " 2>/dev/null";
	ProcessResult run = Process::Run("/bin/sh", { "-c", command });
	INFO(run.Output);
	REQUIRE(run.ExitCode == 0);

	std::istringstream lines(run.Output);
	std::string line;
	std::vector<nlohmann::json> replies;
	while (std::getline(lines, line))
		replies.push_back(nlohmann::json::parse(line));
	REQUIRE(replies.size() == 4);
	for (size_t i = 0; i < replies.size(); i++)
	{
		CHECK(replies[i]["id"] == static_cast<int>(i + 1));
		CHECK_MESSAGE(replies[i]["ok"].get<bool>(), replies[i].dump());
	}
	CHECK(replies[1]["result"]["name"] == "Box");
	CHECK(FileSystem::Exists(directory / "P" / "P.ssproj"));
	CHECK(FileSystem::Exists(directory / "ui.png"));
}

TEST_CASE("The editor rejects bad arguments and unreadable projects")
{
	CHECK(Process::Run(SS_EDITOR_EXECUTABLE, { "--nonsense" }).ExitCode == 64);
	CHECK(Process::Run(SS_EDITOR_EXECUTABLE, { "--size", "10x10" }).ExitCode == 64);
	ProcessResult missing = Process::Run(SS_EDITOR_EXECUTABLE, { "--headless", "--frames", "1", "--project", "/nonexistent/x.ssproj" });
	CHECK(missing.ExitCode == 1);
	CHECK(missing.Output.find("could not open the project") != std::string::npos);
}

#endif
