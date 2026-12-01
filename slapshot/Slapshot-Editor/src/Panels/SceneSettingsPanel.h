#pragma once

#include "EditorContext.h"

#include <string>

namespace Slapshot {

	// The scene's settings (clear colour, gravity, pixel-perfect presentation, post-processing)
	// and the renderer's statistics.
	class SceneSettingsPanel
	{
	public:
		explicit SceneSettingsPanel(EditorContext& context)
			: m_Context(context)
		{
		}

		void OnImGuiRender();
	private:
		EditorContext& m_Context;
		std::string m_Error;
	};

}
