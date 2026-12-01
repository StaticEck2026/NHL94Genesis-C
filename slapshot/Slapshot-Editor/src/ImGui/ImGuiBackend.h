#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Events/Event.h"
#include "Slapshot/Renderer/Texture.h"

#include <imgui.h>

namespace Slapshot {

	// Connects Dear ImGui to a platform: feeds it input and draws what it produces.
	class ImGuiBackend
	{
	public:
		virtual ~ImGuiBackend() = default;

		virtual void NewFrame(float deltaSeconds) = 0;
		virtual void Render(ImDrawData* drawData) = 0;
		// Engine events not consumed by the platform's own input handling.
		virtual void OnEvent(Event& event) = 0;
		// An ImGui texture id for an engine texture, valid until the end of the frame.
		virtual ImTextureID GetTextureID(const Ref<Texture2D>& texture) = 0;

		// The backend for this platform: Metal + GLFW on macOS with a window, the software
		// renderer otherwise.
		static Scope<ImGuiBackend> Create(void* nativeWindow);
	};

}
