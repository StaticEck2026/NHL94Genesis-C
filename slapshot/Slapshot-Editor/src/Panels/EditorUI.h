#pragma once

#include <imgui.h>
#include <nlohmann/json.hpp>

#include <string>

namespace Slapshot::UI {

	// Edits a JSON value in place with widgets that fit its type: checkboxes for booleans,
	// drag fields for numbers and 2-4 number vectors ("Color" fields get a colour picker),
	// combo boxes for the engine's known enumerations, text fields for strings, and trees for
	// objects and arrays. Returns true when the value changed this frame.
	bool EditJson(const char* label, nlohmann::json& value, int depth = 0);

	// A label in a dimmed colour, for hints.
	void HelpText(const char* text);
	// An error message in red.
	void ErrorText(const std::string& text);

}
