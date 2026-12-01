#include <doctest/doctest.h>

#include "TestUtils.h"

#include "Platform/Headless/HeadlessWindow.h"
#include "Slapshot/Core/Application.h"
#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/Core/Input.h"
#include "Slapshot/Core/LayerStack.h"
#include "Slapshot/Core/UUID.h"
#include "Slapshot/Events/KeyEvent.h"
#include "Slapshot/Events/MouseEvent.h"
#include "Slapshot/Renderer/RenderCommand.h"

#include <set>
#include <thread>

using namespace Slapshot;
using namespace Slapshot::Tests;

TEST_CASE("UUIDs are non-zero and unique")
{
	std::set<uint64_t> seen;
	for (int i = 0; i < 10000; i++)
	{
		UUID id;
		CHECK(static_cast<uint64_t>(id) != 0);
		seen.insert(id);
	}
	CHECK(seen.size() == 10000);
	CHECK(static_cast<uint64_t>(UUID(42)) == 42);
	CHECK(std::hash<UUID>()(UUID(42)) == std::hash<uint64_t>()(42));
}

TEST_CASE("Input tracks keys, just-pressed edges, mouse and gamepads")
{
	Input::Reset();

	CHECK_FALSE(Input::IsKeyPressed(Key::A));
	Input::SetKeyState(Key::A, true);
	CHECK(Input::IsKeyPressed(Key::A));
	CHECK(Input::IsKeyJustPressed(Key::A));
	Input::OnFrameEnd();
	CHECK(Input::IsKeyPressed(Key::A));
	CHECK_FALSE(Input::IsKeyJustPressed(Key::A));
	Input::SetKeyState(Key::A, false);
	CHECK(Input::IsKeyJustReleased(Key::A));
	Input::OnFrameEnd();
	CHECK_FALSE(Input::IsKeyJustReleased(Key::A));

	// Out-of-range codes are ignored rather than crashing.
	Input::SetKeyState(60000, true);
	CHECK_FALSE(Input::IsKeyPressed(60000));
	Input::SetMouseButtonState(200, true);
	CHECK_FALSE(Input::IsMouseButtonPressed(200));

	Input::SetMousePosition({ 3.0f, 4.0f });
	CHECK(Input::GetMouseX() == 3.0f);
	CHECK(Input::GetMouseY() == 4.0f);

	CHECK_FALSE(Input::IsGamepadConnected(0));
	Input::SetGamepadConnected(0, true);
	Input::SetGamepadButtonState(0, Gamepad::A, true);
	Input::SetGamepadAxis(0, Gamepad::RightTrigger, 0.75f);
	CHECK(Input::IsGamepadButtonPressed(0, Gamepad::A));
	CHECK(Input::GetGamepadAxis(0, Gamepad::RightTrigger) == 0.75f);
	// Disconnecting releases everything.
	Input::SetGamepadConnected(0, false);
	CHECK_FALSE(Input::IsGamepadButtonPressed(0, Gamepad::A));
	CHECK(Input::GetGamepadAxis(0, Gamepad::RightTrigger) == 0.0f);
	CHECK_FALSE(Input::IsGamepadConnected(Gamepad::MaxGamepads));
	Input::SetGamepadButtonState(Gamepad::MaxGamepads, Gamepad::A, true);

	Input::Reset();
}

TEST_CASE("Files are written atomically, read back and kept inside their root")
{
	TempDirectory directory;
	std::filesystem::path file = directory / "nested/dir/data.bin";
	const std::vector<uint8_t> bytes = { 0, 1, 2, 255 };

	REQUIRE(FileSystem::WriteBinary(file, bytes));
	CHECK(FileSystem::Exists(file));
	CHECK_FALSE(FileSystem::Exists(directory / "nested/dir/data.bin.tmp"));
	CHECK(FileSystem::ReadBinary(file) == bytes);

	REQUIRE(FileSystem::WriteText(directory / "a.txt", "hello"));
	CHECK(FileSystem::ReadText(directory / "a.txt") == "hello");
	REQUIRE(FileSystem::WriteText(directory / "empty.txt", ""));
	CHECK(FileSystem::ReadText(directory / "empty.txt") == "");

	CHECK_FALSE(FileSystem::ReadBinary(directory / "missing"));
	CHECK_FALSE(FileSystem::ReadBinary(directory.GetPath()));

	REQUIRE(FileSystem::Copy(directory / "nested", directory / "copy"));
	CHECK(FileSystem::ReadBinary(directory / "copy/dir/data.bin") == bytes);
	REQUIRE(FileSystem::Remove(directory / "copy"));
	CHECK_FALSE(FileSystem::Exists(directory / "copy"));

	CHECK(FileSystem::IsInside(directory / "nested/dir", directory.GetPath()));
	CHECK(FileSystem::IsInside(directory.GetPath(), directory.GetPath()));
	CHECK_FALSE(FileSystem::IsInside(directory / "../elsewhere", directory.GetPath()));
	CHECK_FALSE(FileSystem::IsInside(directory / "nested/../../x", directory.GetPath()));
	CHECK_FALSE(FileSystem::IsInside("/", directory.GetPath()));

#if defined(SS_PLATFORM_LINUX) || defined(SS_PLATFORM_MACOS)
	SUBCASE("a symlink that points out of the root is outside it")
	{
		TempDirectory outside;
		std::error_code error;
		std::filesystem::create_directory_symlink(outside.GetPath(), directory / "link", error);
		REQUIRE_FALSE(error);
		CHECK_FALSE(FileSystem::IsInside(directory / "link/file", directory.GetPath()));
	}
#endif
}

namespace {

	class RecordingLayer : public Layer
	{
	public:
		RecordingLayer(const std::string& name, std::vector<std::string>& log, bool handleEvents = false)
			: Layer(name), m_Log(log), m_HandleEvents(handleEvents)
		{
		}

		void OnAttach() override { m_Log.push_back(GetName() + ":attach"); }
		void OnDetach() override { m_Log.push_back(GetName() + ":detach"); }
		void OnUpdate(Timestep ts) override { m_Log.push_back(std::format("{}:update {:.2f}", GetName(), ts.GetSeconds())); }
		void OnEvent(Event& event) override
		{
			m_Log.push_back(GetName() + ":event " + event.GetName());
			if (m_HandleEvents)
				event.Handled = true;
		}
	private:
		std::vector<std::string>& m_Log;
		bool m_HandleEvents;
	};

	class TestApplication : public Application
	{
	public:
		TestApplication(const ApplicationSpecification& specification)
			: Application(specification)
		{
		}
	};

}

TEST_CASE("Layers update front to back and receive events back to front; overlays come last")
{
	std::vector<std::string> log;
	{
		LayerStack stack;
		stack.PushOverlay(new RecordingLayer("overlay", log));
		stack.PushLayer(new RecordingLayer("first", log));
		stack.PushLayer(new RecordingLayer("second", log));
		CHECK(stack.GetSize() == 3);

		std::vector<std::string> order;
		for (Layer* layer : stack)
			order.push_back(layer->GetName());
		CHECK(order == std::vector<std::string>{ "first", "second", "overlay" });

		Layer* second = *(stack.begin() + 1);
		stack.PopLayer(second);
		CHECK(stack.GetSize() == 2);
		delete second;
	}
	CHECK(log == std::vector<std::string>{ "overlay:attach", "first:attach", "second:attach", "second:detach", "first:detach", "overlay:detach" });
}

TEST_CASE("A headless application runs frames, dispatches events and closes")
{
	ApplicationSpecification specification;
	specification.Name = "Test";
	specification.Headless = true;
	specification.WindowWidth = 64;
	specification.WindowHeight = 32;

	std::vector<std::string> log;
	TestApplication app(specification);
	CHECK(Application::HasInstance());
	CHECK(&Application::Get() == &app);

	app.PushLayer(new RecordingLayer("game", log));
	app.PushOverlay(new RecordingLayer("ui", log, true));

	app.RunFrame(0.5f);
	CHECK(log == std::vector<std::string>{ "game:attach", "ui:attach", "game:update 0.50", "ui:update 0.50" });

	// The overlay handles the event, so the layer below never sees it.
	log.clear();
	KeyPressedEvent key(Key::A);
	app.OnEvent(key);
	CHECK(log == std::vector<std::string>{ "ui:event KeyPressed" });
	CHECK(key.Handled);

	// Work submitted from another thread runs at the start of the next frame.
	int ran = 0;
	std::thread worker([&] { app.SubmitToMainThread([&] { ran++; }); });
	worker.join();
	CHECK(ran == 0);
	app.RunFrame(0.1f);
	CHECK(ran == 1);

	// Drawing reaches the window's back buffer and is presented by the frame.
	RenderCommand::SetClearColor({ 1.0f, 0.0f, 0.0f, 1.0f });
	RenderCommand::Clear();
	app.RunFrame(0.1f);
	Image frame = app.GetWindow().ReadBackbuffer();
	CHECK(frame.Width == 64);
	CHECK(frame.GetPixel(10, 10) == PackRGBA(255, 0, 0));

	// A resize to zero minimizes: layers stop updating until the window comes back.
	auto& window = static_cast<HeadlessWindow&>(app.GetWindow());
	log.clear();
	WindowResizeEvent minimize(0, 0);
	app.OnEvent(minimize);
	app.RunFrame(0.1f);
	CHECK(std::none_of(log.begin(), log.end(), [](const std::string& line) { return line.find("update") != std::string::npos; }));
	window.Resize(128, 64);
	app.RunFrame(0.1f);
	CHECK(app.GetWindow().ReadBackbuffer().Width == 128);

	CHECK(app.IsRunning());
	window.RequestClose();
	CHECK_FALSE(app.IsRunning());
}

TEST_CASE("Events report their names, categories and text")
{
	MouseButtonPressedEvent press(Mouse::ButtonLeft);
	CHECK(press.IsInCategory(EventCategoryMouse));
	CHECK(press.IsInCategory(EventCategoryInput));
	CHECK_FALSE(press.IsInCategory(EventCategoryKeyboard));
	CHECK(press.ToString() == "MouseButtonPressedEvent: 0");

	MouseScrolledEvent scroll(0.0f, 2.0f);
	CHECK(scroll.GetYOffset() == 2.0f);
	KeyTypedEvent typed(65);
	CHECK(typed.GetCodepoint() == 65);
	KeyPressedEvent repeat(Key::B, true);
	CHECK(repeat.IsRepeat());
	CHECK(WindowResizeEvent(3, 4).ToString() == "WindowResizeEvent: 3, 4");

	EventDispatcher dispatcher(press);
	bool called = false;
	CHECK_FALSE(dispatcher.Dispatch<KeyPressedEvent>([&](KeyPressedEvent&) { called = true; return true; }));
	CHECK(dispatcher.Dispatch<MouseButtonPressedEvent>([&](MouseButtonPressedEvent&) { called = true; return true; }));
	CHECK(called);
	CHECK(press.Handled);
}
