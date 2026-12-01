#pragma once

#include "Slapshot/Events/Event.h"

namespace Slapshot {

	class GamepadConnectedEvent : public Event
	{
	public:
		GamepadConnectedEvent(uint32_t gamepad)
			: m_Gamepad(gamepad)
		{
		}

		uint32_t GetGamepad() const { return m_Gamepad; }

		EVENT_CLASS_TYPE(GamepadConnected)
		EVENT_CLASS_CATEGORY(EventCategoryGamepad | EventCategoryInput)
	private:
		uint32_t m_Gamepad;
	};

	class GamepadDisconnectedEvent : public Event
	{
	public:
		GamepadDisconnectedEvent(uint32_t gamepad)
			: m_Gamepad(gamepad)
		{
		}

		uint32_t GetGamepad() const { return m_Gamepad; }

		EVENT_CLASS_TYPE(GamepadDisconnected)
		EVENT_CLASS_CATEGORY(EventCategoryGamepad | EventCategoryInput)
	private:
		uint32_t m_Gamepad;
	};

}
