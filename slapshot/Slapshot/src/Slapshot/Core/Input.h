#pragma once

#include "Slapshot/Core/KeyCodes.h"

#include <glm/glm.hpp>

namespace Slapshot {

	// Polled input state. The platform window feeds it from OS events; the headless platform, tests
	// and agent tools feed it through the Set* functions, so game code sees one source of truth.
	class Input
	{
	public:
		static bool IsKeyPressed(KeyCode key);
		// True only during the frame in which the key went down / up. Frames are delimited by OnFrameEnd().
		static bool IsKeyJustPressed(KeyCode key);
		static bool IsKeyJustReleased(KeyCode key);

		static bool IsMouseButtonPressed(MouseCode button);
		static glm::vec2 GetMousePosition();
		static float GetMouseX();
		static float GetMouseY();

		static bool IsGamepadConnected(uint32_t gamepad);
		static bool IsGamepadButtonPressed(uint32_t gamepad, GamepadCode button);
		static float GetGamepadAxis(uint32_t gamepad, Gamepad::Axis axis);

		static void SetKeyState(KeyCode key, bool pressed);
		static void SetMouseButtonState(MouseCode button, bool pressed);
		static void SetMousePosition(glm::vec2 position);
		static void SetGamepadConnected(uint32_t gamepad, bool connected);
		static void SetGamepadButtonState(uint32_t gamepad, GamepadCode button, bool pressed);
		static void SetGamepadAxis(uint32_t gamepad, Gamepad::Axis axis, float value);

		// Latches the current key state as "previous" for the just-pressed queries.
		static void OnFrameEnd();
		// Releases everything; used when a window loses focus and between tests.
		static void Reset();
	};

}
