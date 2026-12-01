#include <doctest/doctest.h>

#include "Renderer/RendererTestUtils.h"
#include "TestUtils.h"

#include "Slapshot/MegaDrive/ModuleInstance.h"
#include "Slapshot/Scene/ComponentRegistry.h"
#include "Slapshot/Scene/Entity.h"
#include "Slapshot/Scene/Scene.h"
#include "Slapshot/Scripting/ScriptEngine.h"

using namespace Slapshot;
using namespace Slapshot::Tests;

namespace {

	const std::filesystem::path c_DataDirectory = std::filesystem::path(SS_TEST_DATA_DIR) / "MegaDrive";

	void CopyTestCartridge(EngineFixture& engine)
	{
		for (const char* name : { "TestRom.asm", "TestZ80.z80", "TestRom.ssmd" })
			REQUIRE(FileSystem::Copy(c_DataDirectory / name, engine.Assets / (std::string("md/") + name)));
	}

	Entity AddConsole(Scene& scene, const std::string& module)
	{
		Entity entity = scene.CreateEntity("Console");
		entity.GetComponent<TransformComponent>().Scale = { 8.0f, 7.0f, 1.0f };
		entity.AddComponent<MegaDriveComponent>().ModulePath = module;
		return entity;
	}

	std::string Run(Scene& scene, const std::string& code)
	{
		std::string output;
		bool ok = scene.GetScriptEngine()->Execute(code, output);
		CHECK_MESSAGE(ok, output);
		return output;
	}

	// Advance by whole console frames (a frame is 1/59.92 s).
	void Frames(Scene& scene, int count)
	{
		for (int i = 0; i < count; i++)
			scene.UpdateRuntime(1.0f / 59.0f);
	}

}

TEST_CASE("A Mega Drive module runs inside a scene, paced by game time")
{
	EngineFixture engine;
	CopyTestCartridge(engine);

	Scene scene;
	Entity entity = AddConsole(scene, "md/TestRom.ssmd");
	scene.OnRuntimeStart();

	Frames(scene, 1);
	auto& component = entity.GetComponent<MegaDriveComponent>();
	REQUIRE_MESSAGE(component.Runtime, component.Error);
	MegaDrive::Console& console = component.Runtime->GetConsole();
	CHECK(console.GetFrameCount() == 1);

	// 20 game frames at 59 Hz are 20 console frames; a long stall runs at most 4.
	Frames(scene, 19);
	CHECK(console.GetFrameCount() == 20);
	scene.UpdateRuntime(2.0f);
	CHECK(console.GetFrameCount() == 24);

	// The display texture shows the console's picture (blue top, red bottom).
	REQUIRE(component.Display);
	CHECK(component.Display->GetWidth() == 320);
	CHECK(component.Display->GetHeight() == 224);

	scene.OnViewportResize(32, 28);
	Entity camera = scene.CreateEntity("Camera");
	camera.AddComponent<CameraComponent>().Camera.SetOrthographic(7.0f, -1.0f, 1.0f);
	Ref<Framebuffer> framebuffer = CreateBoundFramebuffer(32, 28);
	scene.RenderRuntime();
	Image image = framebuffer->ReadColor();
	CHECK(image.GetPixel(16, 2) == MegaDrive::Vdp::ColorToRGBA(0x0E00));
	CHECK(image.GetPixel(16, 25) == MegaDrive::Vdp::ColorToRGBA(0x000E));
	CHECK(framebuffer->ReadEntityID(16, 14) == static_cast<int>(entity.GetHandle()));

	// The keyboard drives player 1: Right is bit 3 of the TH-high byte, active low.
	Input::SetKeyState(Key::Right, true);
	Frames(scene, 2);
	CHECK(((console.ReadWorkRam16(4) >> 8) & 0x08) == 0);
	Input::SetKeyState(Key::Right, false);
	Frames(scene, 2);
	CHECK(((console.ReadWorkRam16(4) >> 8) & 0x08) != 0);

	scene.OnRuntimeStop();
	CHECK_FALSE(entity.GetComponent<MegaDriveComponent>().Runtime);
}

TEST_CASE("Lua scripts share state with a running Mega Drive program")
{
	EngineFixture engine;
	CopyTestCartridge(engine);
	engine.Assets.Write("bridge.lua", R"(
		local Script = {}
		function Script:OnUpdate(dt)
			local md = Scene.FindEntityByName("Console"):GetMegaDrive()
			if md:IsRunning() then
				Shared.frames = md:Read("frames")
				Shared.loops = md:Read("loops")
			end
		end
		return Script
	)");

	Scene scene;
	Entity console = AddConsole(scene, "md/TestRom.ssmd");
	scene.CreateEntity("Bridge").AddComponent<ScriptComponent>("bridge.lua");
	scene.OnRuntimeStart();
	Frames(scene, 12);

	Run(scene, "md = Scene.FindEntityByName('Console'):GetMegaDrive()");
	CHECK(Run(scene, "return md:IsRunning(), md:GetError()") == "true\tnil");
	CHECK(std::stoi(Run(scene, "return Shared.frames")) >= 6);
	CHECK(std::stoll(Run(scene, "return Shared.loops")) > 1000);
	CHECK(Run(scene, "return md:GetFrameCount()") == "12");

	// Symbols from the assembler and work RAM access.
	CHECK(std::stoi(Run(scene, "return md:GetSymbol('Start')")) == 0x200);
	CHECK(Run(scene, "return md:GetSymbol('Nothing')") == "nil");
	Run(scene, "md:WriteLong(0xFF8000, 0x12345678) md:WriteWord(0xFF8004, 0xBEEF) md:WriteByte(0xFF8006, 7)");
	CHECK(console.GetComponent<MegaDriveComponent>().Runtime->GetConsole().ReadWorkRam32(0x8000) == 0x12345678);
	CHECK(Run(scene, "return md:ReadLong(0xFF8000), md:ReadWord(0xFF8004), md:ReadByte(0xFF8006)") == "305419896\t48879\t7");
	// The $E00000 mirror reaches the same RAM.
	CHECK(Run(scene, "return md:ReadByte(0xE08006)") == "7");

	// Writing a shared value changes the program's RAM.
	Run(scene, "md:Write('loops', 5)");
	CHECK(console.GetComponent<MegaDriveComponent>().Runtime->GetConsole().ReadWorkRam32(0x0008) == 5);

	// Scripts can drive the console directly.
	Run(scene, "md:SetPaused(true)");
	Frames(scene, 5);
	CHECK(Run(scene, "return md:GetFrameCount(), md:IsPaused()") == "12\ttrue");
	Run(scene, "md:RunFrames(3)");
	CHECK(Run(scene, "return md:GetFrameCount()") == "15");
	CHECK(Run(scene, "local w, h = md:GetDisplaySize() return w, h, md:GetRegister(12)") == "320\t224\t129");
	CHECK(Run(scene, "local r, g, b = md:GetColor(1) return r, g, b") == "1.0\t0.0\t0.0");
	CHECK(Run(scene, "return md:GetPC() ~= nil, #md:GetSharedNames()") == "true\t3");
	CHECK(Run(scene, "return MegaDrive.Button.Start, MegaDrive.Button.Mode") == "128\t2048");

	// Mistakes are Lua errors, not crashes.
	std::string output;
	CHECK_FALSE(scene.GetScriptEngine()->Execute("return md:Read('nope')", output));
	CHECK(output.find("no value named 'nope'") != std::string::npos);
	CHECK_FALSE(scene.GetScriptEngine()->Execute("return md:ReadByte(0x000100)", output));
	CHECK_FALSE(scene.GetScriptEngine()->Execute("return md:ReadLong(0xFFFFFE)", output));
	CHECK_FALSE(scene.GetScriptEngine()->Execute("md:SetButtons(9, 0)", output));
	CHECK_FALSE(scene.GetScriptEngine()->Execute("md:RunFrames(100000)", output));
	CHECK(Run(scene, "return Scene.CreateEntity('Plain'):GetMegaDrive()") == "nil");

	// With input taken away from the keyboard, scripts press the buttons.
	console.GetComponent<MegaDriveComponent>().AcceptInput = false;
	Run(scene, "md:SetPaused(false) md:SetButtons(1, MegaDrive.Button.Right)");
	Frames(scene, 2);
	CHECK(((console.GetComponent<MegaDriveComponent>().Runtime->GetConsole().ReadWorkRam16(4) >> 8) & 0x08) == 0);

	Tests::QuietLog quiet;
	scene.OnRuntimeStop();
}

TEST_CASE("A module's colour RAM can drive a palette asset used by native sprites")
{
	EngineFixture engine;
	CopyTestCartridge(engine);
	engine.Assets.Write("mirror.sspal", R"({ "Rows": [ [], [], [], [] ] })");

	Scene scene;
	Entity entity = AddConsole(scene, "md/TestRom.ssmd");
	entity.GetComponent<MegaDriveComponent>().MirrorPalettePath = "mirror.sspal";
	scene.OnRuntimeStart();
	// The cartridge loads its palette after clearing RAM (about three frames).
	Frames(scene, 8);

	Ref<Palette> palette = AssetManager::GetPalette("mirror.sspal");
	REQUIRE(palette);
	CHECK(palette->GetColor(0, 1) == PackRGBA(255, 0, 0));
	scene.OnRuntimeStop();
}

TEST_CASE("Modules that cannot start report why and are not retried every frame")
{
	EngineFixture engine;
	QuietLog quiet;
	engine.Assets.Write("broken.asm", "\tbogus instruction\n");

	Scene scene;
	Entity broken = AddConsole(scene, "broken.asm");
	Entity outside = AddConsole(scene, "../outside.ssmd");
	Entity empty = AddConsole(scene, "");
	scene.OnRuntimeStart();
	Frames(scene, 3);

	auto& brokenComponent = broken.GetComponent<MegaDriveComponent>();
	CHECK_FALSE(brokenComponent.Runtime);
	CHECK(brokenComponent.Error.find("broken.asm:1") != std::string::npos);
	CHECK(outside.GetComponent<MegaDriveComponent>().Error.find("outside the project") != std::string::npos);
	CHECK(empty.GetComponent<MegaDriveComponent>().Error.empty());

	// Changing the module path through the component API clears the error and retries.
	CopyTestCartridge(engine);
	const ComponentInfo* info = ComponentRegistry::Find("MegaDrive");
	REQUIRE(info);
	std::string error;
	REQUIRE(info->Deserialize(broken, nlohmann::json{ { "ModulePath", "md/TestRom.ssmd" } }, error));
	Frames(scene, 1);
	CHECK(broken.GetComponent<MegaDriveComponent>().Runtime);

	// A paused (not Running) component does not start.
	Entity idle = AddConsole(scene, "md/TestRom.ssmd");
	idle.GetComponent<MegaDriveComponent>().Running = false;
	Frames(scene, 2);
	CHECK_FALSE(idle.GetComponent<MegaDriveComponent>().Runtime);

	// Removing the component stops its console.
	broken.RemoveComponent<MegaDriveComponent>();
	scene.OnRuntimeStop();
}

TEST_CASE("Save RAM is kept in the user data directory between runs")
{
	EngineFixture engine;
	CopyTestCartridge(engine);
	TempDirectory userData;
	setenv("XDG_CONFIG_HOME", userData.GetPath().c_str(), 1);
	setenv("HOME", userData.GetPath().c_str(), 1);

	std::string module = R"({ "Type": "Assembly", "Sources": ["TestRom.asm"], "Z80Sources": ["TestZ80.z80"], "SaveRam": "test/cart.srm" })";
	engine.Assets.Write("md/Saving.ssmd", module);

	std::string error;
	{
		auto instance = MegaDrive::ModuleInstance::Create(engine.Assets / "md/Saving.ssmd", engine.Assets / "build", error);
		REQUIRE_MESSAGE(instance, error);
		instance->GetConsole().GetSaveRam().Write8(1, 0x77);
	}
	auto instance = MegaDrive::ModuleInstance::Create(engine.Assets / "md/Saving.ssmd", engine.Assets / "build", error);
	REQUIRE(instance);
	CHECK(instance->GetConsole().GetSaveRam().Read8(1) == 0x77);
	CHECK(instance->GetSaveRamFile().string().find(userData.GetPath().string()) == 0);
	unsetenv("XDG_CONFIG_HOME");
}
