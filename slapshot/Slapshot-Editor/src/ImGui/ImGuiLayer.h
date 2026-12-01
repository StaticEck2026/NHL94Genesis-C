#pragma once

#include "ImGui/ImGuiBackend.h"
#include "Slapshot/Core/Layer.h"

namespace Slapshot {

	// Owns the Dear ImGui context. Other layers draw their windows between Begin() and End(),
	// which the application calls once a frame around their OnImGuiRender.
	class ImGuiLayer : public Layer
	{
	public:
		ImGuiLayer();
		~ImGuiLayer() override = default;

		void OnAttach() override;
		void OnDetach() override;
		void OnEvent(Event& e) override;

		void Begin(float deltaSeconds);
		void End();

		// When set, mouse and keyboard events ImGui wants are not passed to other layers.
		void BlockEvents(bool block) { m_BlockEvents = block; }

		ImTextureID GetTextureID(const Ref<Texture2D>& texture) { return m_Backend ? m_Backend->GetTextureID(texture) : nullptr; }

		static void SetDarkThemeColors();
	private:
		Scope<ImGuiBackend> m_Backend;
		bool m_BlockEvents = true;
	};

}
