#include "Slapshot/Core/Input.h"

#include <array>
#include <bitset>

namespace Slapshot {

	namespace {

		struct GamepadState
		{
			bool Connected = false;
			std::bitset<Gamepad::Last + 1> Buttons;
			std::array<float, Gamepad::AxisLast + 1> Axes{};
		};

		struct InputState
		{
			std::bitset<Key::Last + 1> Keys;
			std::bitset<Key::Last + 1> PreviousKeys;
			std::bitset<Mouse::Last + 1> MouseButtons;
			glm::vec2 MousePosition{ 0.0f };
			std::array<GamepadState, Gamepad::MaxGamepads> Gamepads;
		};

		InputState s_State;

	}

	bool Input::IsKeyPressed(KeyCode key)
	{
		return key <= Key::Last && s_State.Keys[key];
	}

	bool Input::IsKeyJustPressed(KeyCode key)
	{
		return key <= Key::Last && s_State.Keys[key] && !s_State.PreviousKeys[key];
	}

	bool Input::IsKeyJustReleased(KeyCode key)
	{
		return key <= Key::Last && !s_State.Keys[key] && s_State.PreviousKeys[key];
	}

	bool Input::IsMouseButtonPressed(MouseCode button)
	{
		return button <= Mouse::Last && s_State.MouseButtons[button];
	}

	glm::vec2 Input::GetMousePosition()
	{
		return s_State.MousePosition;
	}

	float Input::GetMouseX()
	{
		return s_State.MousePosition.x;
	}

	float Input::GetMouseY()
	{
		return s_State.MousePosition.y;
	}

	bool Input::IsGamepadConnected(uint32_t gamepad)
	{
		return gamepad < Gamepad::MaxGamepads && s_State.Gamepads[gamepad].Connected;
	}

	bool Input::IsGamepadButtonPressed(uint32_t gamepad, GamepadCode button)
	{
		if (gamepad >= Gamepad::MaxGamepads || button > Gamepad::Last)
			return false;
		const GamepadState& state = s_State.Gamepads[gamepad];
		return state.Connected && state.Buttons[button];
	}

	float Input::GetGamepadAxis(uint32_t gamepad, Gamepad::Axis axis)
	{
		if (gamepad >= Gamepad::MaxGamepads || axis > Gamepad::AxisLast)
			return 0.0f;
		const GamepadState& state = s_State.Gamepads[gamepad];
		return state.Connected ? state.Axes[axis] : 0.0f;
	}

	void Input::SetKeyState(KeyCode key, bool pressed)
	{
		if (key <= Key::Last)
			s_State.Keys[key] = pressed;
	}

	void Input::SetMouseButtonState(MouseCode button, bool pressed)
	{
		if (button <= Mouse::Last)
			s_State.MouseButtons[button] = pressed;
	}

	void Input::SetMousePosition(glm::vec2 position)
	{
		s_State.MousePosition = position;
	}

	void Input::SetGamepadConnected(uint32_t gamepad, bool connected)
	{
		if (gamepad >= Gamepad::MaxGamepads)
			return;
		GamepadState& state = s_State.Gamepads[gamepad];
		state.Connected = connected;
		if (!connected)
		{
			state.Buttons.reset();
			state.Axes.fill(0.0f);
		}
	}

	void Input::SetGamepadButtonState(uint32_t gamepad, GamepadCode button, bool pressed)
	{
		if (gamepad < Gamepad::MaxGamepads && button <= Gamepad::Last)
			s_State.Gamepads[gamepad].Buttons[button] = pressed;
	}

	void Input::SetGamepadAxis(uint32_t gamepad, Gamepad::Axis axis, float value)
	{
		if (gamepad < Gamepad::MaxGamepads && axis <= Gamepad::AxisLast)
			s_State.Gamepads[gamepad].Axes[axis] = value;
	}

	void Input::OnFrameEnd()
	{
		s_State.PreviousKeys = s_State.Keys;
	}

	void Input::Reset()
	{
		s_State = InputState{};
	}

}
