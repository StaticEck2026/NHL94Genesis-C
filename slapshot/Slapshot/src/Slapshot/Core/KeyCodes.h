#pragma once

#include <cstdint>

namespace Slapshot {

	using KeyCode = uint16_t;

	// Values match GLFW's key codes (US layout positions).
	namespace Key {

		enum : KeyCode
		{
			Space = 32, Apostrophe = 39, Comma = 44, Minus = 45, Period = 46, Slash = 47,
			D0 = 48, D1, D2, D3, D4, D5, D6, D7, D8, D9,
			Semicolon = 59, Equal = 61,
			A = 65, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
			LeftBracket = 91, Backslash = 92, RightBracket = 93, GraveAccent = 96,
			Escape = 256, Enter, Tab, Backspace, Insert, Delete, Right, Left, Down, Up,
			PageUp, PageDown, Home, End,
			CapsLock = 280, ScrollLock, NumLock, PrintScreen, Pause,
			F1 = 290, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
			KP0 = 320, KP1, KP2, KP3, KP4, KP5, KP6, KP7, KP8, KP9,
			KPDecimal, KPDivide, KPMultiply, KPSubtract, KPAdd, KPEnter, KPEqual,
			LeftShift = 340, LeftControl, LeftAlt, LeftSuper, RightShift, RightControl, RightAlt, RightSuper, Menu,
			Last = Menu
		};

	}

	using MouseCode = uint8_t;

	namespace Mouse {

		enum : MouseCode
		{
			ButtonLeft = 0, ButtonRight = 1, ButtonMiddle = 2, Button3, Button4, Button5, Button6, Button7,
			Last = Button7
		};

	}

	using GamepadCode = uint8_t;

	// Standard gamepad layout as reported by GLFW's gamepad mappings and Apple's GameController.
	namespace Gamepad {

		enum : GamepadCode
		{
			A = 0, B, X, Y, LeftBumper, RightBumper, Back, Start, Guide, LeftThumb, RightThumb,
			DPadUp, DPadRight, DPadDown, DPadLeft,
			Last = DPadLeft
		};

		enum Axis : uint8_t
		{
			LeftX = 0, LeftY, RightX, RightY, LeftTrigger, RightTrigger,
			AxisLast = RightTrigger
		};

		constexpr uint32_t MaxGamepads = 8;

	}

}
