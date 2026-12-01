#pragma once

#include "EditorContext.h"

#include <string>

namespace Slapshot {

	// The selected entity's name and components, each edited through its serialized fields.
	class PropertiesPanel
	{
	public:
		explicit PropertiesPanel(EditorContext& context)
			: m_Context(context)
		{
		}

		void OnImGuiRender();
	private:
		EditorContext& m_Context;
		// The last rejected edit, shown under its component until the next accepted one.
		std::string m_Error;
		std::string m_ErrorComponent;
	};

}
