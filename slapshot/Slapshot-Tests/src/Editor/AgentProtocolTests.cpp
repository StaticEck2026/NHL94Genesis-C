#ifdef SS_HAS_EDITOR

#include <doctest/doctest.h>

#include "TestUtils.h"

#include "AgentProtocol.h"
#include "EditorContext.h"

#include "Slapshot/Core/Base64.h"

#include <sstream>

using namespace Slapshot;
using namespace Slapshot::Tests;
using Json = nlohmann::json;

namespace {

	// The editor as an agent sees it: a context and its protocol, on the software renderer.
	class AgentSession
	{
	public:
		AgentSession()
		{
			RendererAPI::SetAPI(RendererAPI::API::Software);
			Renderer::Init();
			AudioEngine::Init(AudioBackend::None);
			Input::Reset();
			Context = CreateScope<EditorContext>();
			Protocol = CreateScope<AgentProtocol>(*Context);
		}

		~AgentSession()
		{
			Protocol.reset();
			Context.reset();
			Project::SetActive(nullptr);
			AssetManager::Clear();
			Input::Reset();
			AudioEngine::Shutdown();
			Renderer::Shutdown();
		}

		// Runs a command that must succeed and returns its result.
		Json Call(const std::string& command, const Json& params = Json::object())
		{
			Json reply = Protocol->Execute({ { "id", 1 }, { "command", command }, { "params", params } });
			INFO(command << " " << params.dump());
			REQUIRE_MESSAGE(reply["ok"].get<bool>(), reply.value("error", std::string()));
			return reply["result"];
		}

		// Runs a command that must fail and returns its error message.
		std::string Error(const std::string& command, const Json& params = Json::object())
		{
			Json reply = Protocol->Execute({ { "command", command }, { "params", params } });
			INFO(command << " " << params.dump());
			REQUIRE_FALSE(reply["ok"].get<bool>());
			return reply["error"].get<std::string>();
		}

		Scope<EditorContext> Context;
		Scope<AgentProtocol> Protocol;
		TempDirectory Directory;
	};

	uint32_t PixelFromPng(const Json& screenshot, uint32_t x, uint32_t y)
	{
		auto bytes = Base64::Decode(screenshot["png"].get<std::string>());
		REQUIRE(bytes);
		auto image = Image::LoadFromMemory(*bytes);
		REQUIRE(image);
		return image->GetPixel(x, y);
	}

}

TEST_CASE("The protocol answers malformed requests and unknown commands with errors")
{
	AgentSession session;
	CHECK(session.Protocol->ExecuteLine("not json").find("not valid JSON") != std::string::npos);
	Json reply = session.Protocol->Execute({ { "id", "abc" }, { "command", "nope" } });
	CHECK(reply["id"] == "abc");
	CHECK_FALSE(reply["ok"].get<bool>());
	CHECK(reply["error"].get<std::string>().find("unknown command") != std::string::npos);
	CHECK_FALSE(session.Protocol->Execute(Json::array())["ok"].get<bool>());
	CHECK_FALSE(session.Protocol->Execute({ { "command", "help" }, { "params", 5 } })["ok"].get<bool>());

	// Every command is described.
	Json help = session.Call("help");
	CHECK(help["commands"].size() == session.Protocol->GetCommands().size());
	for (const char* name : { "entity.create", "component.set", "runtime.step", "viewport.screenshot", "lua.execute", "md.state", "md.disassemble", "asset.image" })
		CHECK_MESSAGE(help["commands"].contains(name), name);

	// Wrong parameter types are reported, never thrown.
	CHECK(session.Error("entity.create", { { "name", 5 } }).find("\"name\" must be a string") != std::string::npos);
	CHECK(session.Error("runtime.step", { { "frames", "many" } }).find("integer") != std::string::npos);
	CHECK(session.Error("runtime.step", { { "frames", -1 } }).find("between 0 and 36000") != std::string::npos);
	CHECK(session.Error("viewport.resize", { { "width", 0 }, { "height", 10 } }).find("between 1") != std::string::npos);
	CHECK(session.Error("entity.get", { { "entity", "ghost" } }) == "no such entity");
	CHECK(session.Error("lua.execute", { { "code", "return 1" } }).find("play mode") != std::string::npos);
}

TEST_CASE("Line-based serving: one request per line, one reply per line, quit ends the session")
{
	AgentSession session;
	std::istringstream input(
		"{\"id\": 1, \"command\": \"entity.create\", \"params\": {\"name\": \"A\"}}\n"
		"\n"
		"{\"id\": 2, \"command\": \"bogus\"}\n"
		"{\"id\": 3, \"command\": \"editor.quit\"}\n"
		"{\"id\": 4, \"command\": \"entity.create\"}\n");
	std::ostringstream output;
	uint32_t failures = session.Protocol->Serve(input, output);
	CHECK(failures == 1);
	CHECK(session.Protocol->IsQuitRequested());

	std::istringstream lines(output.str());
	std::vector<Json> replies;
	std::string line;
	while (std::getline(lines, line))
		replies.push_back(Json::parse(line));
	REQUIRE(replies.size() == 3);
	CHECK(replies[0]["id"] == 1);
	CHECK(replies[0]["ok"].get<bool>());
	CHECK_FALSE(replies[1]["ok"].get<bool>());
	CHECK(replies[2]["id"] == 3);
	// The request after quit was not run.
	CHECK(session.Context->GetActiveScene()->GetAllEntities().size() == 1);
}

TEST_CASE("An agent builds and plays a small game entirely through the protocol")
{
	AgentSession session;
	std::filesystem::path root = session.Directory / "Pong";
	session.Call("project.new", { { "directory", root.string() }, { "name", "Pong" } });
	CHECK(FileSystem::Exists(root / "Pong.ssproj"));
	CHECK(FileSystem::Exists(root / "Assets/Scenes/Main.sscene"));

	// Art from text, a palette, and a script.
	Json image = session.Call("asset.image", { { "path", "ball.png" }, { "palette", { "#FFFFFF", "#FF0000" } },
		{ "rows", { "1001", "0110", "0110", "1001" } }, { "scale", 2 } });
	CHECK(image["width"] == 8);
	session.Call("asset.palette", { { "path", "teams.sspal" }, { "rows", Json::array({ Json::array({ "#00000000", "#00FF00" }), Json::array({ "#00000000", "#0000FF" }) }) } });
	session.Call("asset.write", { { "path", "scripts/paddle.lua" }, { "text", R"(
		local Paddle = {}
		function Paddle:OnUpdate(dt)
			local x, y = self.entity:GetPosition()
			if Input.IsKeyPressed(Key.Up) then y = y + 10 * dt end
			if Input.IsKeyPressed(Key.Down) then y = y - 10 * dt end
			self.entity:SetPosition(x, y)
			Shared.paddleY = y
		end
		return Paddle
	)" } });
	CHECK(session.Call("asset.list")["files"].size() >= 4);
	CHECK(session.Call("asset.read", { { "path", "scripts/paddle.lua" } })["text"].get<std::string>().find("OnUpdate") != std::string::npos);

	// The scene.
	session.Call("entity.create", { { "name", "Camera" }, { "components", { { "Camera", { { "OrthographicSize", 20 } } } } } });
	Json paddle = session.Call("entity.create", { { "name", "Paddle" }, { "components", {
		{ "Transform", { { "Translation", { -8, 0, 0 } }, { "Scale", { 1, 4, 1 } } } },
		{ "SpriteRenderer", { { "Color", { 0, 1, 0, 1 } } } },
		{ "Script", { { "ScriptPath", "scripts/paddle.lua" } } } } } });
	CHECK(paddle["components"].size() == 3);
	session.Call("entity.create", { { "name", "Ball" }, { "components", {
		{ "Transform", { { "Scale", { 2, 2, 1 } } } },
		{ "SpriteRenderer", { { "TexturePath", "ball.png" } } },
		{ "Rigidbody2D", { { "BodyType", "Dynamic" } } },
		{ "CircleCollider2D", Json::object() } } } });
	session.Call("component.set", { { "entity", "Ball" }, { "component", "Rigidbody2D" }, { "fields", { { "GravityScale", 0 } } } });
	session.Call("scene.settings", { { "set", { { "ClearColor", { 0, 0, 0.2, 1 } } } } });
	session.Call("scene.save");
	CHECK(session.Call("entity.list")["entities"].size() == 3);

	// A broken field is rejected and leaves the component as it was.
	CHECK(session.Error("component.set", { { "entity", "Ball" }, { "component", "SpriteRenderer" }, { "fields", { { "Color", "white" } } } }).find("SpriteRenderer.Color") != std::string::npos);
	CHECK(session.Error("component.add", { { "entity", "Ball" }, { "component", "Text" }, { "fields", { { "Text", 3 } } } }).find("Text.Text") != std::string::npos);
	CHECK_FALSE(session.Call("entity.get", { { "entity", "Ball" } })["Components"].contains("Text"));

	// Edit view: a screenshot through the editor camera.
	session.Call("viewport.resize", { { "width", 200 }, { "height", 200 } });
	session.Call("viewport.camera", { { "x", 0 }, { "y", 0 }, { "zoom", 20 } });
	Json editShot = session.Call("viewport.screenshot", { { "path", "shots/edit.png" }, { "colliders", true } });
	CHECK(FileSystem::Exists(root / "Assets/shots/edit.png"));
	CHECK(editShot["width"] == 200);
	session.Call("entity.select", { { "entity", "Paddle" } });
	CHECK(session.Call("editor.status")["selected"]["name"] == "Paddle");

	// Play: the script moves the paddle with the keyboard.
	session.Call("runtime.play");
	CHECK(session.Call("editor.status")["state"] == "play");
	session.Call("input.key", { { "key", "Up" }, { "pressed", true } });
	session.Call("runtime.step", { { "frames", 30 } });
	session.Call("input.key", { { "key", "Up" }, { "pressed", false } });
	double paddleY = std::stod(session.Call("lua.execute", { { "code", "return Shared.paddleY" } })["output"].get<std::string>());
	CHECK(paddleY == doctest::Approx(5.0).epsilon(0.02));

	// The play view is drawn through the scene camera: the paddle is green, the background dark blue.
	Json playShot = session.Call("viewport.screenshot", { { "inline", true } });
	// Paddle at x = -8 of a 20-unit view: 10% from the left edge; y = +5 is 25% from the top.
	CHECK(PixelFromPng(playShot, 20, 50) == PackRGBA(0, 255, 0));
	CHECK(PixelFromPng(playShot, 100, 190) == PackRGBA(0, 0, 51));
	CHECK(session.Call("entity.pick", { { "x", 20 }, { "y", 50 } })["name"] == "Paddle");
	CHECK(session.Call("script.errors")["errors"].empty());

	// Stopping restores the edited scene: the paddle is back at y = 0.
	session.Call("runtime.stop");
	CHECK(session.Call("entity.get", { { "entity", "Paddle" } })["Components"]["Transform"]["Translation"][1] == 0.0);

	// Prefabs and reopening the project.
	session.Call("prefab.save", { { "entity", "Ball" }, { "path", "prefabs/ball.ssprefab" } });
	session.Call("prefab.instantiate", { { "path", "prefabs/ball.ssprefab" }, { "x", 3 } });
	CHECK(session.Call("entity.list")["entities"].size() == 4);
	session.Call("project.save");
	session.Call("project.open", { { "path", (root / "Pong.ssproj").string() } });
	CHECK(session.Call("entity.list")["entities"].size() == 3);

	// Paths outside the project are refused.
	CHECK(session.Error("asset.write", { { "path", "../escape.txt" }, { "text", "x" } }).find("outside") != std::string::npos);
	CHECK(session.Error("asset.write", { { "path", "/tmp/escape.txt" }, { "text", "x" } }).find("relative") != std::string::npos);
	CHECK(session.Error("scene.save", { { "path", "../../x.sscene" } }).find("outside") != std::string::npos);
}

TEST_CASE("An agent builds, runs and debugs a Mega Drive module through the protocol")
{
	AgentSession session;
	std::filesystem::path root = session.Directory / "MD";
	session.Call("project.new", { { "directory", root.string() }, { "name", "MD" } });
	std::filesystem::path data = std::filesystem::path(SS_TEST_DATA_DIR) / "MegaDrive";
	for (const char* name : { "TestRom.asm", "TestZ80.z80", "TestRom.ssmd" })
	{
		auto text = FileSystem::ReadText(data / name);
		REQUIRE(text);
		session.Call("asset.write", { { "path", std::string("md/") + name }, { "text", *text } });
	}

	// Building reports diagnostics without running anything.
	Json build = session.Call("md.build", { { "module", "md/TestRom.ssmd" } });
	CHECK(build["success"].get<bool>());
	CHECK(build["shared"].size() == 3);
	session.Call("asset.write", { { "path", "md/bad.asm" }, { "text", "\tmove.l d0,\n" } });
	Json bad = session.Call("md.build", { { "module", "md/bad.asm" } });
	CHECK_FALSE(bad["success"].get<bool>());
	CHECK(bad["errors"][0].get<std::string>().find("bad.asm:1") != std::string::npos);

	session.Call("entity.create", { { "name", "Console" }, { "components", {
		{ "Transform", { { "Scale", { 16, 14, 1 } } } },
		{ "MegaDrive", { { "ModulePath", "md/TestRom.ssmd" } } } } } });
	CHECK(session.Error("md.state", { { "entity", "Console" } }).find("play mode") != std::string::npos);

	session.Call("runtime.play");
	session.Call("runtime.step", { { "frames", 10 } });
	Json state = session.Call("md.state", { { "entity", "Console" } });
	CHECK(state["kind"] == "emulated");
	CHECK(state["frame"].get<uint64_t>() >= 9);
	CHECK(state["shared"]["frames"].get<int64_t>() >= 6);
	CHECK(state["m68000"]["pc"].get<std::string>().starts_with("$"));
	CHECK(state["z80"]["running"].get<bool>());

	Json symbols = session.Call("md.symbols", { { "entity", "Console" }, { "filter", "Int" } });
	CHECK(symbols["VInt"] == "$0002D8");
	Json disassembly = session.Call("md.disassemble", { { "entity", "Console" }, { "address", "$000200" }, { "count", 3 } });
	CHECK(disassembly["lines"][0]["label"] == "Start");
	CHECK(disassembly["lines"][0]["text"].get<std::string>().find("move") != std::string::npos);

	session.Call("md.write", { { "entity", "Console" }, { "address", "$FF8000" }, { "hex", "DEADBEEF" } });
	CHECK(session.Call("md.memory", { { "entity", "Console" }, { "address", "0xFF8000" }, { "length", 4 } })["hex"] == "DEADBEEF");
	CHECK(session.Error("md.write", { { "entity", "Console" }, { "address", 0 }, { "hex", "00" } }).find("not writable") != std::string::npos);

	// Breakpoint at the vertical interrupt, then single steps.
	session.Call("md.pause", { { "entity", "Console" }, { "paused", true } });
	Json breakpoints = session.Call("md.breakpoint", { { "entity", "Console" }, { "address", "$0002D8" } });
	CHECK(breakpoints["breakpoints"].size() == 1);
	Json stepped = session.Call("md.step", { { "entity", "Console" }, { "frames", 1 } });
	CHECK(stepped["breakpointHit"].get<bool>());
	CHECK(stepped["pc"] == "$0002D8");
	stepped = session.Call("md.step", { { "entity", "Console" }, { "instructions", 1 } });
	CHECK(stepped["pc"] != "$0002D8");
	session.Call("md.breakpoint", { { "entity", "Console" }, { "clear", true } });

	CHECK(session.Call("md.vdp", { { "entity", "Console" } })["registers"][12] == "$81");
	CHECK(session.Call("md.sprites", { { "entity", "Console" } })["sprites"].is_array());
	Json screen = session.Call("md.image", { { "entity", "Console" }, { "what", "screen" }, { "path", "shots/md.png" } });
	CHECK(screen["width"] == 320);
	CHECK(session.Call("md.image", { { "entity", "Console" }, { "what", "palette" } })["width"] == 16);
	CHECK(session.Call("md.image", { { "entity", "Console" }, { "what", "tiles" }, { "count", 64 } })["width"] == 256);
	CHECK(session.Error("md.image", { { "entity", "Console" }, { "what", "everything" } }).find("screen, planeA") != std::string::npos);

	session.Call("md.buttons", { { "entity", "Console" }, { "player", 1 }, { "buttons", { "Start", "A" } } });
	CHECK(session.Error("md.buttons", { { "entity", "Console" }, { "player", 1 }, { "buttons", { "Turbo" } } }).find("unknown button") != std::string::npos);

	session.Call("md.savestate", { { "entity", "Console" }, { "path", "states/a.state" } });
	session.Call("md.step", { { "entity", "Console" }, { "frames", 5 } });
	session.Call("md.savestate", { { "entity", "Console" }, { "path", "states/a.state" }, { "load", true } });
	session.Call("md.reset", { { "entity", "Console" } });
	CHECK(session.Call("md.state", { { "entity", "Console" } })["frame"] == 0);
	session.Call("runtime.stop");
}

#endif
