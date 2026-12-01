#include "Panels/EditorUI.h"

#include <imgui_stdlib.h>

#include <array>
#include <cmath>
#include <cstring>
#include <string_view>

namespace Slapshot::UI {

	namespace {

		// String fields whose values come from a fixed set.
		const std::vector<const char*>* FindChoices(std::string_view key)
		{
			static const std::vector<const char*> filter = { "Nearest", "Linear" };
			static const std::vector<const char*> bodyType = { "Static", "Dynamic", "Kinematic" };
			static const std::vector<const char*> scaleMode = { "IntegerScale", "Fit", "Stretch" };
			if (key == "Filter")
				return &filter;
			if (key == "BodyType")
				return &bodyType;
			if (key == "ScaleMode")
				return &scaleMode;
			return nullptr;
		}

		bool IsNumberVector(const nlohmann::json& value)
		{
			if (!value.is_array() || value.size() < 2 || value.size() > 4)
				return false;
			for (const auto& element : value)
			{
				if (!element.is_number())
					return false;
			}
			return true;
		}

	}

	bool EditJson(const char* label, nlohmann::json& value, int depth)
	{
		// Very deep or very large values are shown, not edited, to keep the inspector usable.
		constexpr size_t c_MaxArrayElements = 64;
		bool changed = false;
		ImGui::PushID(label);

		if (value.is_boolean())
		{
			bool flag = value.get<bool>();
			if (ImGui::Checkbox(label, &flag))
			{
				value = flag;
				changed = true;
			}
		}
		else if (value.is_number_integer())
		{
			int64_t number = value.get<int64_t>();
			if (ImGui::DragScalar(label, ImGuiDataType_S64, &number, 0.25f))
			{
				value = number;
				changed = true;
			}
		}
		else if (value.is_number_float())
		{
			float number = value.get<float>();
			if (ImGui::DragFloat(label, &number, 0.05f, 0.0f, 0.0f, "%.3f") && std::isfinite(number))
			{
				value = number;
				changed = true;
			}
		}
		else if (value.is_string())
		{
			std::string text = value.get<std::string>();
			if (const auto* choices = FindChoices(label))
			{
				if (ImGui::BeginCombo(label, text.c_str()))
				{
					for (const char* choice : *choices)
					{
						if (ImGui::Selectable(choice, text == choice))
						{
							value = choice;
							changed = true;
						}
					}
					ImGui::EndCombo();
				}
			}
			else if (ImGui::InputText(label, &text, ImGuiInputTextFlags_EnterReturnsTrue))
			{
				value = text;
				changed = true;
			}
		}
		else if (IsNumberVector(value))
		{
			std::array<float, 4> numbers{};
			for (size_t i = 0; i < value.size(); i++)
				numbers[i] = value[i].get<float>();

			bool edited = false;
			if (std::strcmp(label, "Color") == 0 || std::strcmp(label, "ClearColor") == 0)
				edited = value.size() == 4 ? ImGui::ColorEdit4(label, numbers.data()) : ImGui::ColorEdit3(label, numbers.data());
			else if (std::strcmp(label, "Rotation") == 0)
			{
				// Shown in degrees, stored in radians.
				std::array<float, 4> degrees{};
				for (size_t i = 0; i < value.size(); i++)
					degrees[i] = numbers[i] * 57.2957795f;
				if (ImGui::DragScalarN(label, ImGuiDataType_Float, degrees.data(), static_cast<int>(value.size()), 0.5f))
				{
					for (size_t i = 0; i < value.size(); i++)
						numbers[i] = degrees[i] / 57.2957795f;
					edited = true;
				}
			}
			else
				edited = ImGui::DragScalarN(label, ImGuiDataType_Float, numbers.data(), static_cast<int>(value.size()), 0.05f);

			if (edited)
			{
				for (size_t i = 0; i < value.size(); i++)
					value[i] = numbers[i];
				changed = true;
			}
		}
		else if (value.is_object())
		{
			bool open = depth == 0 || ImGui::TreeNodeEx(label, ImGuiTreeNodeFlags_DefaultOpen);
			if (open)
			{
				for (auto it = value.begin(); it != value.end(); ++it)
					changed |= EditJson(it.key().c_str(), it.value(), depth + 1);
				if (depth != 0)
					ImGui::TreePop();
			}
		}
		else if (value.is_array())
		{
			if (ImGui::TreeNode(label, "%s [%zu]", label, value.size()))
			{
				if (value.size() > c_MaxArrayElements)
				{
					HelpText("Too many elements to edit here (use the matching tool or a script).");
				}
				else
				{
					for (size_t i = 0; i < value.size(); i++)
						changed |= EditJson(std::to_string(i).c_str(), value[i], depth + 1);
				}
				ImGui::TreePop();
			}
		}
		else
		{
			ImGui::TextDisabled("%s: (empty)", label);
		}

		ImGui::PopID();
		return changed;
	}

	void HelpText(const char* text)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.6f, 0.6f, 1.0f));
		ImGui::TextWrapped("%s", text);
		ImGui::PopStyleColor();
	}

	void ErrorText(const std::string& text)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.4f, 0.4f, 1.0f));
		ImGui::TextWrapped("%s", text.c_str());
		ImGui::PopStyleColor();
	}

}
