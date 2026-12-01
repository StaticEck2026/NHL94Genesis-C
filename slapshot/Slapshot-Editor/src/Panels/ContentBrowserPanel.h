#pragma once

#include "EditorContext.h"

#include <filesystem>
#include <string>

namespace Slapshot {

	// Browses the project's asset directory. Double-clicking a scene opens it; the context menu
	// assigns images, scripts, audio and modules to the selected entity.
	class ContentBrowserPanel
	{
	public:
		explicit ContentBrowserPanel(EditorContext& context)
			: m_Context(context)
		{
		}

		void OnImGuiRender();
	private:
		void AssignToSelection(const std::string& assetPath);
	private:
		EditorContext& m_Context;
		std::filesystem::path m_CurrentDirectory;
		std::string m_Error;
	};

}
