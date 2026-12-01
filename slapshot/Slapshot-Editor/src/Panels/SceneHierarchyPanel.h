#pragma once

#include "EditorContext.h"

namespace Slapshot {

	// The list of entities in the active scene: selection, creation, deletion, duplication.
	class SceneHierarchyPanel
	{
	public:
		explicit SceneHierarchyPanel(EditorContext& context)
			: m_Context(context)
		{
		}

		void OnImGuiRender();
	private:
		EditorContext& m_Context;
	};

}
