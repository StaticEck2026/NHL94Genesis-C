#include <doctest/doctest.h>

#include "TestUtils.h"

#include "Slapshot/Physics/PhysicsWorld2D.h"
#include "Slapshot/Scene/Entity.h"
#include "Slapshot/Scene/Scene.h"
#include "Slapshot/Scene/SceneSerializer.h"
#include "Slapshot/Scripting/ScriptBindings.h"
#include "Slapshot/Scripting/ScriptEngine.h"

using namespace Slapshot;
using namespace Slapshot::Tests;

namespace {

	Entity AddScripted(Scene& scene, const std::string& name, const std::string& script)
	{
		Entity entity = scene.CreateEntity(name);
		entity.AddComponent<ScriptComponent>(script);
		return entity;
	}

	// Runs Lua in the scene and returns its result; fails the test on a Lua error.
	std::string Run(Scene& scene, const std::string& code)
	{
		std::string output;
		bool ok = scene.GetScriptEngine()->Execute(code, output);
		CHECK_MESSAGE(ok, output);
		return output;
	}

}

TEST_CASE("Script callbacks run in order: OnCreate, OnUpdate each frame, OnDestroy")
{
	EngineFixture engine;
	engine.Assets.Write("life.lua", R"(
		local Script = {}
		function Script:OnCreate() Shared.log = (Shared.log or "") .. "create;" end
		function Script:OnUpdate(dt) Shared.log = Shared.log .. string.format("update %.2f;", dt) end
		function Script:OnDestroy() Shared.log = Shared.log .. "destroy;" end
		return Script
	)");

	Scene scene;
	Entity entity = AddScripted(scene, "E", "life.lua");
	scene.OnRuntimeStart();
	CHECK(Run(scene, "return Shared.log") == "create;");

	scene.UpdateRuntime(0.25f);
	scene.UpdateRuntime(0.5f);
	CHECK(Run(scene, "return Shared.log") == "create;update 0.25;update 0.50;");

	scene.DestroyEntity(entity);
	CHECK(Run(scene, "return Shared.log") == "create;update 0.25;update 0.50;destroy;");
	CHECK(scene.GetScriptEngine()->GetErrors().empty());
	scene.OnRuntimeStop();
}

TEST_CASE("Each entity has its own script instance; Shared is common to all")
{
	EngineFixture engine;
	engine.Assets.Write("counter.lua", R"(
		local Script = {}
		function Script:OnCreate() self.count = 0 end
		function Script:OnUpdate(dt)
			self.count = self.count + 1
			Shared.total = (Shared.total or 0) + 1
			Shared[self.entity:GetName()] = self.count
		end
		return Script
	)");

	Scene scene;
	AddScripted(scene, "A", "counter.lua");
	AddScripted(scene, "B", "counter.lua");
	scene.OnRuntimeStart();
	for (int i = 0; i < 3; i++)
		scene.UpdateRuntime(0.016f);

	CHECK(Run(scene, "return Shared.A, Shared.B, Shared.total") == "3\t3\t6");
	scene.OnRuntimeStop();
}

TEST_CASE("Scripts move, rotate and scale their entity")
{
	EngineFixture engine;
	engine.Assets.Write("mover.lua", R"(
		local Script = {}
		function Script:OnUpdate(dt)
			local x, y, z = self.entity:GetPosition()
			self.entity:SetPosition(x + 10 * dt, y - 1, z)
			self.entity:SetRotation(self.entity:GetRotation() + 0.5)
			local sx, sy = self.entity:GetScale()
			self.entity:SetScale(sx * 2, sy * 3)
		end
		return Script
	)");

	Scene scene;
	Entity entity = AddScripted(scene, "E", "mover.lua");
	scene.OnRuntimeStart();
	scene.UpdateRuntime(0.5f);

	auto& transform = entity.GetComponent<TransformComponent>();
	CHECK(transform.Translation == glm::vec3(5.0f, -1.0f, 0.0f));
	CHECK(transform.Rotation.z == doctest::Approx(0.5f));
	CHECK(transform.Scale == glm::vec3(2.0f, 3.0f, 1.0f));
	scene.OnRuntimeStop();
}

TEST_CASE("Scripts read input")
{
	EngineFixture engine;
	Scene scene;
	scene.OnRuntimeStart();

	CHECK(Run(scene, "return Input.IsKeyPressed(Key.Space)") == "false");
	Input::SetKeyState(Key::Space, true);
	CHECK(Run(scene, "return Input.IsKeyPressed(Key.Space), Input.IsKeyJustPressed(Key.Space)") == "true\ttrue");
	Input::OnFrameEnd();
	CHECK(Run(scene, "return Input.IsKeyJustPressed(Key.Space)") == "false");
	Input::SetKeyState(Key::Space, false);
	CHECK(Run(scene, "return Input.IsKeyJustReleased(Key.Space)") == "true");

	Input::SetMouseButtonState(Mouse::ButtonRight, true);
	Input::SetMousePosition({ 12.0f, 34.0f });
	CHECK(Run(scene, "local x, y = Input.GetMousePosition() return Input.IsMouseButtonPressed(Mouse.Right), x, y") == "true\t12.0\t34.0");

	Input::SetGamepadConnected(1, true);
	Input::SetGamepadButtonState(1, Gamepad::Start, true);
	Input::SetGamepadAxis(1, Gamepad::LeftX, -0.5f);
	CHECK(Run(scene, "return Input.IsGamepadConnected(1), Input.IsGamepadButtonPressed(1, Gamepad.Start), Input.GetGamepadAxis(1, GamepadAxis.LeftX)") == "true\ttrue\t-0.5");
	CHECK(Run(scene, "return Input.IsGamepadConnected(0), Input.IsGamepadButtonPressed(0, Gamepad.A)") == "false\tfalse");

	CHECK(Run(scene, "return Key.A, Key.Z, Key.D0, Key.F1, Key.Up") == "65\t90\t48\t290\t265");
	scene.OnRuntimeStop();
}

TEST_CASE("Scripts create, find, inspect and destroy entities")
{
	EngineFixture engine;
	Scene scene;
	scene.CreateEntity("Existing");
	scene.OnRuntimeStart();

	Run(scene, R"(
		local e = Scene.CreateEntity("Spawned")
		e:SetPosition(3, 4)
		Shared.spawned = e
	)");
	Entity spawned = scene.FindEntityByName("Spawned");
	REQUIRE(spawned);
	CHECK(spawned.GetComponent<TransformComponent>().Translation == glm::vec3(3.0f, 4.0f, 0.0f));

	CHECK(Run(scene, "return Scene.FindEntityByName('Existing'):GetName()") == "Existing");
	CHECK(Run(scene, "return Scene.FindEntityByName('Nobody')") == "nil");
	CHECK(Run(scene, "return #Scene.GetEntities()") == "2");
	CHECK(Run(scene, "return Shared.spawned == Scene.FindEntityByName('Spawned'), Shared.spawned == Scene.FindEntityByName('Existing')") == "true\tfalse");
	CHECK(Run(scene, "return tostring(Shared.spawned)") == "Entity(Spawned)");
	CHECK(Run(scene, "return Shared.spawned:GetUUID()") == std::to_string(static_cast<uint64_t>(spawned.GetUUID())));

	Run(scene, "Shared.spawned:SetName('Renamed')");
	CHECK(spawned.GetName() == "Renamed");

	Run(scene, "Shared.spawned:Destroy()");
	CHECK_FALSE(scene.FindEntityByName("Renamed"));
	CHECK(Run(scene, "return Shared.spawned:IsValid(), tostring(Shared.spawned)") == "false\tEntity(destroyed)");

	// Using a destroyed entity is an error the script can catch, not a crash.
	CHECK(Run(scene, "return pcall(function() return Shared.spawned:GetName() end)").starts_with("false"));
	scene.OnRuntimeStop();
}

TEST_CASE("Scripts add, read, change and remove every kind of component")
{
	EngineFixture engine;
	Scene scene;
	Entity entity = scene.CreateEntity("E");
	scene.OnRuntimeStart();
	Run(scene, "e = Scene.FindEntityByName('E')");

	Run(scene, R"(
		e:AddComponent("SpriteRenderer", { Color = { 1, 0, 0, 1 }, SortingLayer = 4 })
		e:AddComponent("CircleRenderer")
		e:AddComponent("Text", { Text = "hi" })
		e:AddComponent("Camera", { OrthographicSize = 20 })
		e:AddComponent("Tilemap", { TileWidth = 16, Layers = { { Name = "L", Width = 2, Height = 1, Tiles = { 1, 2 } } } })
		e:AddComponent("Rigidbody2D", { BodyType = "Dynamic" })
		e:AddComponent("BoxCollider2D", { Size = { 1, 2 } })
		e:AddComponent("CircleCollider2D", { Radius = 2 })
		e:AddComponent("SpriteAnimator", { Animations = { { Name = "a", Frames = { { SourceRect = { 0, 0, 8, 8 }, Duration = 0.5 } } } } })
		e:AddComponent("AudioSource", { Volume = 0.25 })
		e:AddComponent("MegaDrive", { PAL = true })
	)");

	CHECK(entity.GetComponent<SpriteRendererComponent>().Color == glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
	CHECK(entity.GetComponent<SpriteRendererComponent>().SortingLayer == 4);
	CHECK(entity.HasComponent<CircleRendererComponent>());
	CHECK(entity.GetComponent<TextComponent>().Text == "hi");
	CHECK(entity.GetComponent<CameraComponent>().Camera.GetOrthographicSize() == 20.0f);
	CHECK(entity.GetComponent<TilemapComponent>().Layers[0].Tiles == std::vector<uint32_t>{ 1, 2 });
	CHECK(entity.GetComponent<Rigidbody2DComponent>().Type == Rigidbody2DComponent::BodyType::Dynamic);
	CHECK(entity.GetComponent<BoxCollider2DComponent>().Size == glm::vec2(1.0f, 2.0f));
	CHECK(entity.GetComponent<CircleCollider2DComponent>().Radius == 2.0f);
	CHECK(entity.GetComponent<SpriteAnimatorComponent>().Animations.size() == 1);
	CHECK(entity.GetComponent<AudioSourceComponent>().Volume == 0.25f);
	CHECK(entity.GetComponent<MegaDriveComponent>().PAL);

	CHECK(Run(scene, "return e:HasComponent('Text'), e:HasComponent('Script')") == "true\tfalse");
	CHECK(Run(scene, "local c = e:GetComponent('SpriteRenderer') return c.SortingLayer, c.Color[1], c.Filter") == "4\t1.0\tNearest");
	CHECK(Run(scene, "return e:GetComponent('Script')") == "nil");

	Run(scene, "e:SetComponent('Text', { Text = 'changed' })");
	CHECK(entity.GetComponent<TextComponent>().Text == "changed");

	Run(scene, "e:RemoveComponent('Text')");
	CHECK_FALSE(entity.HasComponent<TextComponent>());

	// Mistakes are Lua errors with a useful message.
	std::string output;
	CHECK_FALSE(scene.GetScriptEngine()->Execute("e:AddComponent('Nonsense')", output));
	CHECK(output.find("unknown component 'Nonsense'") != std::string::npos);
	CHECK_FALSE(scene.GetScriptEngine()->Execute("e:SetComponent('SpriteRenderer', { Color = 'red' })", output));
	CHECK(output.find("SpriteRenderer.Color") != std::string::npos);
	CHECK_FALSE(scene.GetScriptEngine()->Execute("e:SetComponent('Text', { Text = 'x' })", output));
	CHECK_FALSE(scene.GetScriptEngine()->Execute("e:RemoveComponent('Transform')", output));
	CHECK_FALSE(scene.GetScriptEngine()->Execute("e:SetComponent('SpriteRenderer', { Color = function() end })", output));

	QuietLog quiet;
	scene.OnRuntimeStop();
}

TEST_CASE("Scripts drive physics and receive collision callbacks")
{
	EngineFixture engine;
	engine.Assets.Write("ball.lua", R"(
		local Script = {}
		function Script:OnCreate()
			self.entity:SetLinearVelocity(4, 0)
		end
		function Script:OnCollisionBegin(other) Shared.hit = other:GetName() end
		function Script:OnCollisionEnd(other) Shared.left = other:GetName() end
		return Script
	)");

	Scene scene;
	scene.GetSettings().Gravity = { 0.0f, 0.0f };

	Entity ball = AddScripted(scene, "Ball", "ball.lua");
	ball.GetComponent<TransformComponent>().Translation = { -3.0f, 0.0f, 0.0f };
	ball.AddComponent<Rigidbody2DComponent>().Type = Rigidbody2DComponent::BodyType::Dynamic;
	ball.AddComponent<CircleCollider2DComponent>();

	Entity trigger = scene.CreateEntity("Trigger");
	trigger.AddComponent<Rigidbody2DComponent>();
	trigger.AddComponent<BoxCollider2DComponent>().IsSensor = true;

	scene.OnRuntimeStart();
	for (int i = 0; i < 180; i++)
		scene.UpdateRuntime(1.0f / 60.0f);

	CHECK(Run(scene, "return Shared.hit, Shared.left") == "Trigger\tTrigger");
	CHECK(ball.GetComponent<TransformComponent>().Translation.x > 3.0f);

	Run(scene, "b = Scene.FindEntityByName('Ball')");
	CHECK(Run(scene, "local x, y = b:GetLinearVelocity() return x, y") == "4.0\t0.0");
	Run(scene, "b:SetLinearVelocity(0, 0) b:ApplyLinearImpulse(0, 2)");
	CHECK(scene.GetPhysicsWorld()->GetLinearVelocity(ball).y > 0.0f);
	Run(scene, "b:ApplyForce(1, 0) b:ApplyTorque(1) b:SetAngularVelocity(2)");
	CHECK(Run(scene, "return b:GetAngularVelocity(), b:GetMass() > 0") == "2.0\ttrue");

	// SetPosition teleports the body too.
	Run(scene, "b:SetPosition(50, 60)");
	glm::vec2 position;
	float angle;
	scene.GetPhysicsWorld()->GetTransform(ball, position, angle);
	CHECK(position == glm::vec2(50.0f, 60.0f));

	CHECK(Run(scene, "local hit = Physics.Raycast(-10, 0, 10, 0) return hit.entity:GetName(), hit.x, hit.normalX") == "Trigger\t-0.5\t-1.0");
	CHECK(Run(scene, "return Physics.Raycast(-10, 30, 10, 30)") == "nil");
	Run(scene, "Physics.SetGravity(0, -5)");
	CHECK(Run(scene, "return Physics.GetGravity()") == "0.0\t-5.0");
	CHECK(scene.GetSettings().Gravity.y == -5.0f);
	scene.OnRuntimeStop();
}

TEST_CASE("Scripts spawn prefabs")
{
	EngineFixture engine;
	Scene scene;
	Entity bullet = scene.CreateEntity("Bullet");
	bullet.AddComponent<SpriteRendererComponent>();
	REQUIRE(SceneSerializer::SavePrefab(bullet, engine.Assets / "bullet.ssprefab"));
	scene.DestroyEntity(bullet);

	scene.OnRuntimeStart();
	CHECK(Run(scene, "local b = Scene.Instantiate('bullet.ssprefab', 2, 3) local x, y = b:GetPosition() return b:GetName(), x, y, b:HasComponent('SpriteRenderer')") == "Bullet\t2.0\t3.0\ttrue");
	Run(scene, "for i = 1, 4 do Scene.Instantiate('bullet.ssprefab', i, 0) end");
	CHECK(scene.GetAllEntities().size() == 5);

	QuietLog quiet;
	CHECK(Run(scene, "return Scene.Instantiate('missing.ssprefab')") == "nil");
	scene.OnRuntimeStop();
}

TEST_CASE("Entities spawned at run time get their scripts; scripts may destroy anything, including themselves")
{
	EngineFixture engine;
	engine.Assets.Write("spawner.lua", R"(
		local Script = {}
		function Script:OnUpdate(dt)
			if not self.done then
				self.done = true
				local child = Scene.CreateEntity("Child")
				child:AddComponent("Script", { ScriptPath = "child.lua" })
			end
		end
		return Script
	)");
	engine.Assets.Write("child.lua", R"(
		local Script = {}
		function Script:OnCreate() Shared.childCreated = true end
		function Script:OnUpdate(dt)
			Shared.childUpdates = (Shared.childUpdates or 0) + 1
			local victim = Scene.FindEntityByName("Victim")
			if victim then victim:Destroy() end
			if Shared.childUpdates == 2 then self.entity:Destroy() end
		end
		function Script:OnDestroy() Shared.childDestroyed = true end
		return Script
	)");

	Scene scene;
	AddScripted(scene, "Spawner", "spawner.lua");
	scene.CreateEntity("Victim");
	scene.OnRuntimeStart();

	for (int i = 0; i < 5; i++)
		scene.UpdateRuntime(0.016f);

	CHECK(Run(scene, "return Shared.childCreated, Shared.childUpdates, Shared.childDestroyed") == "true\t2\ttrue");
	CHECK_FALSE(scene.FindEntityByName("Child"));
	CHECK_FALSE(scene.FindEntityByName("Victim"));
	CHECK(scene.FindEntityByName("Spawner"));
	CHECK(scene.GetScriptEngine()->GetErrors().empty());
	scene.OnRuntimeStop();
}

TEST_CASE("Script errors are reported, disable only the failing script and never stop the scene")
{
	EngineFixture engine;
	QuietLog quiet;
	engine.Assets.Write("syntax.lua", "this is not lua");
	engine.Assets.Write("notable.lua", "return 42");
	engine.Assets.Write("thrower.lua", R"(
		local Script = {}
		function Script:OnUpdate(dt)
			Shared.throws = (Shared.throws or 0) + 1
			error("boom")
		end
		return Script
	)");
	engine.Assets.Write("good.lua", R"(
		local Script = {}
		function Script:OnUpdate(dt) Shared.good = (Shared.good or 0) + 1 end
		return Script
	)");

	Scene scene;
	AddScripted(scene, "Syntax", "syntax.lua");
	AddScripted(scene, "NoTable", "notable.lua");
	AddScripted(scene, "Missing", "nowhere.lua");
	Entity thrower = AddScripted(scene, "Thrower", "thrower.lua");
	AddScripted(scene, "Good", "good.lua");
	AddScripted(scene, "Empty", "");

	scene.OnRuntimeStart();
	for (int i = 0; i < 3; i++)
		scene.UpdateRuntime(0.016f);

	// The thrower ran once and was switched off; the good script kept running.
	CHECK(Run(scene, "return Shared.throws, Shared.good") == "1\t3");

	const auto& errors = scene.GetScriptEngine()->GetErrors();
	REQUIRE(errors.size() == 4);
	CHECK(errors[0].Script == "syntax.lua");
	CHECK(errors[1].Message.find("must return a table") != std::string::npos);
	CHECK(errors[2].Message.find("could not read script") != std::string::npos);
	CHECK(errors[3].Entity == thrower.GetUUID());
	CHECK(errors[3].Message.find("boom") != std::string::npos);
	// The message includes where it happened.
	CHECK(errors[3].Message.find("thrower.lua:5") != std::string::npos);

	scene.GetScriptEngine()->ClearErrors();
	CHECK(scene.GetScriptEngine()->GetErrors().empty());
	scene.OnRuntimeStop();
}

TEST_CASE("A script stuck in an infinite loop is aborted")
{
	EngineFixture engine;
	QuietLog quiet;
	engine.Assets.Write("loop.lua", R"(
		local Script = {}
		function Script:OnUpdate(dt) while true do end end
		return Script
	)");

	Scene scene;
	AddScripted(scene, "Loop", "loop.lua");
	scene.OnRuntimeStart();
	scene.UpdateRuntime(0.016f);

	REQUIRE(scene.GetScriptEngine()->GetErrors().size() == 1);
	CHECK(scene.GetScriptEngine()->GetErrors()[0].Message.find("ran for too long") != std::string::npos);

	// The budget is per callback: later work still runs.
	CHECK(Run(scene, "local n = 0 for i = 1, 100000 do n = n + i end return n") == "5000050000");
	scene.OnRuntimeStop();
}

TEST_CASE("Scripts are sandboxed")
{
	EngineFixture engine;
	QuietLog quiet;
	engine.Assets.Write("lib/util.lua", "return { Double = function(x) return x * 2 end }");
	TempDirectory outside;
	outside.Write("secret.lua", "return 'secret'");

	Scene scene;
	scene.OnRuntimeStart();

	CHECK(Run(scene, "return io, os, package, debug, dofile, loadfile, load") == "nil\tnil\tnil\tnil\tnil\tnil\tnil");
	CHECK(Run(scene, "return getmetatable(Scene.CreateEntity('x'))") == "false");
	// The standard pure libraries are there.
	CHECK(Run(scene, "return math.floor(2.5), string.upper('a'), #table.pack(1, 2), utf8.char(65)") == "2\tA\t2\tA");

	// require loads from the asset directory, caches, and cannot leave it.
	CHECK(Run(scene, "return require('lib.util').Double(21)") == "42");
	CHECK(Run(scene, "return require('lib.util') == require('lib.util')") == "true");

	std::string output;
	CHECK_FALSE(scene.GetScriptEngine()->Execute("return require('nothing')", output));
	CHECK(output.find("module 'nothing' not found") != std::string::npos);
	std::string escape = "return require('../" + outside.GetPath().filename().string() + "/secret')";
	CHECK_FALSE(scene.GetScriptEngine()->Execute(escape, output));

	CHECK_FALSE(scene.GetScriptEngine()->Execute("return 1 +", output));
	scene.OnRuntimeStop();
}

TEST_CASE("Scripts control animation, tilemaps, palettes, audio and scene settings")
{
	EngineFixture engine;
	Scene scene;

	Image art(1, 1, PackRGBA(255, 0, 0));
	REQUIRE(art.SavePNG(engine.Assets / "art.png"));
	engine.Assets.Write("colors.sspal", R"({ "Rows": [ ["#00000000", "#FF0000", "#00FF00", "#0000FF"] ] })");

	Entity entity = scene.CreateEntity("E");
	auto& sprite = entity.AddComponent<SpriteRendererComponent>();
	sprite.TexturePath = "art.png";
	sprite.PalettePath = "colors.sspal";
	auto& animator = entity.AddComponent<SpriteAnimatorComponent>();
	animator.AddFromGrid("idle", 0, 0, 1, { 8.0f, 8.0f }, 0.1f);
	animator.AddFromGrid("jump", 0, 1, 1, { 8.0f, 8.0f }, 0.1f, false);
	auto& tilemap = entity.AddComponent<TilemapComponent>();
	tilemap.Layers.emplace_back();
	tilemap.Layers[0].Resize(4, 4);

	scene.OnRuntimeStart();
	Run(scene, "e = Scene.FindEntityByName('E')");

	CHECK(Run(scene, "return e:PlayAnimation('jump'), e:PlayAnimation('fly')") == "true\tfalse");
	CHECK(entity.GetComponent<SpriteAnimatorComponent>().CurrentAnimation == 1);
	scene.UpdateRuntime(1.0f);
	CHECK(Run(scene, "return e:IsAnimationFinished()") == "true");

	Run(scene, "e:SetTile(0, 1, 2, 7, true, false, true, 3)");
	CHECK(entity.GetComponent<TilemapComponent>().Layers[0].GetTile(1, 2) == Tile::Make(7, true, false, true, 3));
	CHECK(Run(scene, "return e:GetTile(0, 1, 2), e:GetTile(0, 0, 0), e:GetTile(0, 99, 99)") == "7\tnil\tnil");
	Run(scene, "e:SetTile(0, 1, 2, nil)");
	CHECK(entity.GetComponent<TilemapComponent>().Layers[0].GetTile(1, 2) == Tile::Empty);
	Run(scene, "e:SetTile(0, 500, 500, 1)"); // outside the layer: ignored
	Run(scene, "e:SetLayerScroll(0, 12, -3)");
	CHECK(entity.GetComponent<TilemapComponent>().Layers[0].Scroll == glm::vec2(12.0f, -3.0f));
	std::string output;
	CHECK_FALSE(scene.GetScriptEngine()->Execute("e:SetTile(5, 0, 0, 1)", output));

	Run(scene, "e:SetPaletteColor(0, 1, 0, 0, 1)");
	CHECK(entity.GetComponent<SpriteRendererComponent>().PaletteAsset->GetColor(0, 1) == PackRGBA(0, 0, 255));
	CHECK(Run(scene, "return e:GetPaletteColor(0, 2)") == "0.0\t1.0\t0.0\t1.0");
	Run(scene, "e:RotatePalette(0, 1, 3, 1)");
	CHECK(entity.GetComponent<SpriteRendererComponent>().PaletteAsset->GetColor(0, 2) == PackRGBA(0, 0, 255));

	// One second of a 440 Hz tone as a WAV-free clip is not needed here: a missing file must
	// simply not play.
	{
		QuietLog quiet;
		CHECK(Run(scene, "return Audio.Play('missing.wav')") == "0");
	}
	Run(scene, "Audio.SetMasterVolume(0.5)");
	CHECK(Run(scene, "return Audio.GetMasterVolume(), Audio.IsPlaying(12345)") == "0.5\tfalse");
	Run(scene, "Audio.Stop(12345)");

	Run(scene, "Scene.SetClearColor(0.25, 0.5, 0.75)");
	CHECK(scene.GetSettings().ClearColor == glm::vec4(0.25f, 0.5f, 0.75f, 1.0f));
	CHECK(Run(scene, "return Scene.GetFrameCount(), Scene.GetTime()") == "1\t1.0");

	// Non-finite numbers are rejected at the boundary.
	CHECK_FALSE(scene.GetScriptEngine()->Execute("e:SetPosition(0/0, 1)", output));
	CHECK_FALSE(scene.GetScriptEngine()->Execute("e:SetScale(math.huge, 1)", output));
	QuietLog quiet;
	scene.OnRuntimeStop();
}

TEST_CASE("OnDestroy runs for every scripted entity when the scene stops")
{
	EngineFixture engine;
	engine.Assets.Write("bye.lua", R"(
		local Script = {}
		function Script:OnDestroy() Counter.value = Counter.value + 1 end
		return Script
	)");

	Scene scene;
	AddScripted(scene, "A", "bye.lua");
	AddScripted(scene, "B", "bye.lua");
	scene.OnRuntimeStart();
	Run(scene, "Counter = { value = 0 } Shared.counter = Counter");

	// Capture the count through a log sink, since the engine is gone after the stop.
	int destroyed = 0;
	Run(scene, "local old = Counter Counter = setmetatable({}, { __index = old, __newindex = function(t, k, v) rawset(old, k, v) Log.Info('destroyed') end })");
	uint32_t sink = Log::AddSink([&](const LogMessage& message) { destroyed += message.Text == "destroyed"; });
	LogLevel previous = Log::GetLevel();
	Log::SetLevel(LogLevel::Info);
	{
		QuietLog quiet;
		scene.OnRuntimeStop();
	}
	Log::SetLevel(previous);
	Log::RemoveSink(sink);

	CHECK(destroyed == 2);
	CHECK(scene.GetScriptEngine() == nullptr);
}

namespace {

	struct DestructorProbe
	{
		bool* Destroyed;
		~DestructorProbe() { *Destroyed = true; }
	};

	bool s_ProbeDestroyed = false;

	int RaiseWithLiveObject(lua_State* L)
	{
		DestructorProbe probe{ &s_ProbeDestroyed };
		return luaL_error(L, "raised with a live C++ object");
	}

}

TEST_CASE("A Lua error raised in a binding runs the destructors of the binding's objects")
{
	// Lua is compiled as C++, so lua_error unwinds instead of longjmp-ing over C++ frames.
	lua_State* L = luaL_newstate();
	REQUIRE(L);
	s_ProbeDestroyed = false;
	lua_pushcfunction(L, RaiseWithLiveObject);
	CHECK(lua_pcall(L, 0, 0, 0) == LUA_ERRRUN);
	CHECK(std::string(lua_tostring(L, -1)) == "raised with a live C++ object");
	CHECK(s_ProbeDestroyed);
	lua_close(L);
}
