#include "Panels/ConsolePanel.h"

#include "Panels/EditorUI.h"
#include "Slapshot/Scripting/ScriptEngine.h"

#include <imgui.h>
#include <imgui_stdlib.h>

namespace Slapshot {

	ConsolePanel::ConsolePanel(EditorContext& context)
		: m_Context(context)
	{
		m_Sink = Log::AddSink([this](const LogMessage& message)
		{
			std::scoped_lock lock(m_Mutex);
			m_Messages.push_back({ message.Level, std::format("[{}] {}", message.Logger, message.Text) });
			if (m_Messages.size() > MaxMessages)
				m_Messages.pop_front();
			m_ScrollToBottom = true;
		});
	}

	ConsolePanel::~ConsolePanel()
	{
		Log::RemoveSink(m_Sink);
	}

	void ConsolePanel::Clear()
	{
		std::scoped_lock lock(m_Mutex);
		m_Messages.clear();
	}

	void ConsolePanel::OnImGuiRender()
	{
		ImGui::Begin("Console");

		if (ImGui::Button("Clear"))
			Clear();

		float inputHeight = ImGui::GetFrameHeightWithSpacing();
		ImGui::BeginChild("Messages", ImVec2(0, -inputHeight), false, ImGuiWindowFlags_HorizontalScrollbar);
		{
			std::scoped_lock lock(m_Mutex);
			for (const Message& message : m_Messages)
			{
				ImVec4 color = message.Level >= LogLevel::Error ? ImVec4(1.0f, 0.4f, 0.4f, 1.0f)
					: (message.Level == LogLevel::Warn ? ImVec4(1.0f, 0.85f, 0.4f, 1.0f) : ImVec4(0.85f, 0.85f, 0.85f, 1.0f));
				ImGui::PushStyleColor(ImGuiCol_Text, color);
				ImGui::TextUnformatted(message.Text.c_str());
				ImGui::PopStyleColor();
			}
			if (m_ScrollToBottom)
			{
				ImGui::SetScrollHereY(1.0f);
				m_ScrollToBottom = false;
			}
		}
		ImGui::EndChild();

		ScriptEngine* scripts = m_Context.GetActiveScene()->GetScriptEngine();
		ImGui::BeginDisabled(scripts == nullptr);
		if (ImGui::InputTextWithHint("##lua", scripts ? "Lua (Enter to run)" : "Lua runs while the scene plays", &m_Input, ImGuiInputTextFlags_EnterReturnsTrue) && scripts)
		{
			std::string output;
			bool ok = scripts->Execute(m_Input, output);
			if (ok)
				SS_INFO("> {}{}{}", m_Input, output.empty() ? "" : "  =  ", output);
			m_Input.clear();
			ImGui::SetKeyboardFocusHere(-1);
		}
		ImGui::EndDisabled();

		ImGui::End();
	}

}
