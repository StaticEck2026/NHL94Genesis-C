-- The Slapshot feature test: exercises every scripting API, every component, physics, audio,
-- prefabs and Mega Drive modules (assembly + Z80, C, and NHL '94 when its ROM is available).
-- Results go to Shared.FeatureTest = { done, passed, failures = {...}, skipped = {...} }.
local Checks = require("Scripts.lib.Checks")
local Check, Near, Raises, Skip = Checks.Check, Checks.Near, Checks.Raises, Checks.Skip

local Runner = {}

local function Find(name)
	local entity = Scene.FindEntityByName(name)
	Check("entity exists: " .. name, entity ~= nil)
	return entity
end

function Runner:OnCreate()
	self.frame = 0
	Shared.FeatureTest = { done = false, passed = 0, failures = {}, skipped = {} }
	Checks.Begin(Shared.FeatureTest)

	-- require caches modules and stays inside the assets.
	Check("require returns the same module", require("Scripts.lib.Checks") == Checks)
	Raises("require of a missing module", function() require("Scripts.lib.Nothing") end)
	-- The sandbox has no file or OS access.
	Check("no io", io == nil)
	Check("no os", os == nil)
	Check("no load", load == nil)

	-- Log and print
	Log.Info("Feature test starting")
	Log.Warn("Feature test warning (expected)")
	print("print goes to the log")

	-- Input
	Check("key constants", Key.A == 65 and Key.Space == 32 and Key.F12 == 301)
	Check("no key pressed", not Input.IsKeyPressed(Key.Space))
	Check("no key just pressed", not Input.IsKeyJustPressed(Key.Space))
	Check("no key just released", not Input.IsKeyJustReleased(Key.Space))
	Check("no mouse button", not Input.IsMouseButtonPressed(Mouse.Left))
	local mx, my = Input.GetMousePosition()
	Check("mouse position", type(mx) == "number" and type(my) == "number")
	Check("gamepad constants", Gamepad.Start == 7 and GamepadAxis.LeftX == 0)
	Check("no gamepad 7", not Input.IsGamepadConnected(7))
	Check("gamepad button reads false", not Input.IsGamepadButtonPressed(7, Gamepad.A))
	Check("gamepad axis reads 0", Input.GetGamepadAxis(7, GamepadAxis.LeftX) == 0)

	-- Scene
	Check("all entities", #Scene.GetEntities() >= 14)
	Check("time starts at 0", Scene.GetTime() == 0 and Scene.GetFrameCount() == 0)
	Scene.SetClearColor(0.08, 0.09, 0.12, 1)

	-- Entities and components
	local temp = Scene.CreateEntity("Temp")
	Check("create entity", temp ~= nil and temp:IsValid() and temp:GetName() == "Temp")
	temp:SetName("Temporary")
	Check("rename", temp:GetName() == "Temporary" and Scene.FindEntityByName("Temporary") == temp)
	Check("uuid is a string", type(temp:GetUUID()) == "string")
	Check("tostring", tostring(temp) == "Entity(Temporary)")
	temp:AddComponent("SpriteRenderer", { Color = { 1, 0, 1, 1 }, SortingLayer = 9 })
	Check("has component", temp:HasComponent("SpriteRenderer") and not temp:HasComponent("Script"))
	local sprite = temp:GetComponent("SpriteRenderer")
	Check("component fields", sprite.SortingLayer == 9 and sprite.Color[1] == 1 and sprite.Filter == "Nearest")
	temp:SetComponent("SpriteRenderer", { FlipX = true })
	Check("component patch keeps other fields", temp:GetComponent("SpriteRenderer").FlipX and temp:GetComponent("SpriteRenderer").SortingLayer == 9)
	temp:RemoveComponent("SpriteRenderer")
	Check("remove component", not temp:HasComponent("SpriteRenderer"))
	for _, name in ipairs({ "CircleRenderer", "Text", "Camera", "Tilemap", "SpriteAnimator", "Rigidbody2D",
		"BoxCollider2D", "CircleCollider2D", "AudioSource", "MegaDrive" }) do
		temp:AddComponent(name)
		Check("add " .. name, temp:HasComponent(name) and temp:GetComponent(name) ~= nil)
	end
	Raises("unknown component", function() temp:AddComponent("Nope") end)
	Raises("bad field type", function() temp:SetComponent("Text", { Text = 5 }) end)
	Raises("Transform cannot be removed", function() temp:RemoveComponent("Transform") end)
	temp:SetPosition(1, 2, 3)
	local x, y, z = temp:GetPosition()
	Check("position", x == 1 and y == 2 and z == 3)
	temp:SetRotation(0.5)
	Near("rotation", temp:GetRotation(), 0.5)
	temp:SetScale(2, 3)
	local sx, sy = temp:GetScale()
	Check("scale", sx == 2 and sy == 3)
	Raises("non-finite position", function() temp:SetPosition(0 / 0, 0) end)
	self.temp = temp
	temp:Destroy()

	-- Prefabs
	local spawned = Scene.Instantiate("Prefabs/Ball.ssprefab", 6, 8)
	Check("instantiate prefab", spawned ~= nil and spawned:GetName() == "Ball" and spawned:HasComponent("Rigidbody2D"))
	local px, py = spawned:GetPosition()
	Check("prefab position", px == 6 and py == 8)
	-- A distinct name keeps Find("Ball") pointing at the scene's ball.
	spawned:SetName("Spawned Ball")
	self.spawned = spawned

	-- Tilemap
	local background = Find("Background")
	Check("tile read", background:GetTile(0, 0, 2) == 1)
	background:SetTile(0, 0, 0, 3, true, false, false, 0)
	Check("tile write", background:GetTile(0, 0, 0) == 3)
	background:SetTile(0, 0, 0, nil)
	Check("tile clear", background:GetTile(0, 0, 0) == nil)
	background:SetLayerScroll(1, 4, 0)
	Check("layer scroll", background:GetComponent("Tilemap").Layers[2].Scroll[1] == 4)
	Raises("missing layer", function() background:SetTile(9, 0, 0, 1) end)

	-- Palettes
	local indexed = Find("Indexed")
	local r, g, b, a = indexed:GetPaletteColor(0, 2)
	Check("palette read", r == 1 and g == 0 and b == 0 and a == 1)
	indexed:SetPaletteColor(1, 1, 0, 1, 1)
	local _, g2, b2 = indexed:GetPaletteColor(1, 1)
	Check("palette write", g2 == 1 and b2 == 1)
	indexed:RotatePalette(1, 1, 3, 1)
	local _, g3 = indexed:GetPaletteColor(1, 2)
	Check("palette rotate", g3 == 1)

	-- Animation
	local animated = Find("Animated")
	Check("play animation", animated:PlayAnimation("Cycle"))
	Check("unknown animation", not animated:PlayAnimation("Missing"))
	Check("animation running", not animated:IsAnimationFinished())
	self.animated = animated

	-- Physics
	local gx, gy = Physics.GetGravity()
	Near("gravity", gy, -9.8)
	Check("gravity x", gx == 0)
	local hit = Physics.Raycast(0, -3, 0, -20)
	Check("raycast hits the ground", hit ~= nil and hit.entity:GetName() == "Ground")
	Near("raycast point", hit and hit.y or 0, -7.5, 0.01)
	Check("raycast miss", Physics.Raycast(100, 100, 101, 101) == nil)
	Physics.SetGravity(0, -9.8)
	local ball = Find("Ball")
	Check("mass", ball:GetMass() > 0)
	ball:ApplyForce(1, 0)
	ball:ApplyTorque(0.1)
	ball:ApplyLinearImpulse(0.01, 0)
	ball:SetAngularVelocity(0.5)
	Near("angular velocity", ball:GetAngularVelocity(), 0.5)
	local vx, vy = ball:GetLinearVelocity()
	Check("linear velocity", type(vx) == "number" and type(vy) == "number")
	ball:SetLinearVelocity(0, 0)
	self.ballStartY = select(2, ball:GetPosition())

	-- Audio
	local voice = Audio.Play("Audio/Beep.wav", 0.2, 0.0, false)
	Check("audio play", voice > 0 and Audio.IsPlaying(voice))
	Audio.SetVolume(voice, 0.1)
	Audio.Stop(voice)
	Check("audio stop", not Audio.IsPlaying(voice))
	Audio.SetMasterVolume(0.8)
	Near("master volume", Audio.GetMasterVolume(), 0.8)
	Audio.SetMasterVolume(1)
	Check("missing clip does not play", Audio.Play("Audio/Missing.wav") == 0)

	-- Shared state between scripts
	Shared.Greeting = "hello"

	-- Mega Drive: start the assembly module now (it would otherwise start on the first update).
	local asm = Find("Asm Console"):GetMegaDrive()
	Check("asm module starts", asm:Start() and asm:IsRunning())
	Check("asm module has no error", asm:GetError() == nil)
	Check("asm symbol", asm:GetSymbol("Start") == 0x200)
	Check("asm unknown symbol", asm:GetSymbol("Nothing") == nil)
	Check("asm shared names", #asm:GetSharedNames() == 3)
	self.asm = asm

	-- The C module needs an m68k toolchain; without one it is skipped, not failed.
	local cConsole = Find("C Console"):GetMegaDrive()
	if cConsole:Start() then
		self.c = cConsole
	elseif string.find(cConsole:GetError() or "", "toolchain", 1, true) then
		Skip("C module", "no m68k GCC toolchain")
	else
		Check("C module starts: " .. tostring(cConsole:GetError()), false)
	end

	local nhl = Find("NHL94 Console"):GetMegaDrive()
	Check("NHL '94 handle", nhl ~= nil)
	self.nhl = nhl
	Check("plain entity has no Mega Drive", Scene.FindEntityByName("Label"):GetMegaDrive() == nil)
end

function Runner:OnUpdate(dt)
	self.frame = self.frame + 1
	local frame = self.frame

	if frame == 2 then
		Check("deferred destroy", not self.temp:IsValid())
		Check("time advances", Scene.GetTime() > 0 and Scene.GetFrameCount() >= 1)
		Check("shared state", Shared.Greeting == "hello")
		self.animationStart = self.animated:GetComponent("SpriteRenderer").SourceRect[1]
	end

	-- A C program clears its variables when it starts, so shared values are written once it
	-- has run a few frames (the console runs at 59.92 Hz, so it may not have run on frame 1).
	if frame == 10 and self.c then
		Check("C program started", self.c:GetFrameCount() > 2)
		self.c:Write("in", 7)
		self.c:SetButtons(1, MegaDrive.Button.Start)
	end

	if frame == 20 then
		Check("animation advances", self.animated:GetComponent("SpriteRenderer").SourceRect[1] ~= self.animationStart)
		Check("ball falls", select(2, Find("Ball"):GetPosition()) < self.ballStartY)
	end

	if frame == 60 then
		local asm = self.asm
		Check("asm frames counted", asm:Read("frames") > 0)
		Check("asm main loop runs", asm:Read("loops") > 100)
		asm:WriteWord(0xFF9000, 0x1234)
		Check("asm work RAM", asm:ReadWord(0xFF9000) == 0x1234 and asm:ReadByte(0xFF9001) == 0x34)
		asm:WriteLong(0xFF9004, 0x01020304)
		Check("asm work RAM long", asm:ReadLong(0xFF9004) == 0x01020304)
		local r, g, b = asm:GetColor(1)
		Check("asm colour RAM", r == 1 and g == 0 and b == 0)
		Check("asm VDP register", asm:GetRegister(12) == 129)
		local w, h = asm:GetDisplaySize()
		Check("asm display", w == 320 and h == 224)
		Check("asm PC", type(asm:GetPC()) == "number")
		Raises("asm RAM bounds", function() asm:ReadByte(0x100) end)
		local count = asm:GetFrameCount()
		asm:SetPaused(true)
		Check("asm paused", asm:IsPaused())
		asm:Write("loops", 4242)
		Check("asm shared write", asm:Read("loops") == 4242)
		asm:RunFrames(2)
		Check("asm run frames", asm:GetFrameCount() == count + 2)
		Check("asm main loop resumes from the written value", asm:Read("loops") > 4242)
		asm:SetPaused(false)

		-- The mirrored palette follows the module's colour RAM.
		local mr, mg = Find("Mirrored"):GetPaletteColor(0, 1)
		Check("mirrored palette", mr == 1 and mg == 0)

		if self.c then
			Check("C shared out", self.c:Read("out") == 15)
			Check("C score", self.c:Read("score") > 0)
			local buttons = self.c:GetSymbol("buttons")
			Check("C pad", buttons ~= nil and self.c:ReadWord(buttons) == MegaDrive.Button.Start)
		end
	end

	if frame == 90 then
		if self.nhl:IsRunning() then
			self.nhlCount = self.nhl:Read("Vcount")
		else
			Skip("NHL '94", "not running (set SLAPSHOT_NHL94_ROM and enable the NHL94 Console)")
		end
	end

	if frame == 150 then
		Check("ball hit something", (Shared.BallHits or 0) > 0)
		Check("ball landed on the ground", Shared.BallLastHit == "Ground" or Shared.BallLastHit == "Ball" or Shared.BallLastHit == "Spawned Ball")
		if self.nhlCount then
			Check("NHL '94 runs", self.nhl:Read("Vcount") ~= self.nhlCount and self.nhl:GetError() == nil)
		end
		self.spawned:Destroy()
		local results = Shared.FeatureTest
		results.done = true
		Log.Info(string.format("Feature test: %d passed, %d failed, %d skipped", results.passed, #results.failures, #results.skipped))
	end
end

return Runner
