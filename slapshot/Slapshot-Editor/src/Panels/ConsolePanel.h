#pragma once

#include "EditorContext.h"

#include <deque>
#include <mutex>
#include <string>

namespace Slapshot {

	// Log messages and an input line for Lua while the scene plays.
	class ConsolePanel
	{
	public:
		static constexpr size_t MaxMessages = 2000;

		explicit ConsolePanel(EditorContext& context);
		~ConsolePanel();

		ConsolePanel(const ConsolePanel&) = delete;
		ConsolePanel& operator=(const ConsolePanel&) = delete;

		void OnImGuiRender();
		void Clear();
	private:
		struct Message
		{
			LogLevel Level;
			std::string Text;
		};

		EditorContext& m_Context;
		uint32_t m_Sink;
		std::mutex m_Mutex;
		std::deque<Message> m_Messages;
		std::string m_Input;
		bool m_ScrollToBottom = false;
	};

}
