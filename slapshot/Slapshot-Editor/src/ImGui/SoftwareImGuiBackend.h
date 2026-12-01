#pragma once

#include "ImGui/ImGuiBackend.h"

#include <vector>

namespace Slapshot {

	// Dear ImGui on the engine's renderer and event system. Used headless (tests, agents) and
	// on platforms without a native ImGui back end.
	class SoftwareImGuiBackend : public ImGuiBackend
	{
	public:
		SoftwareImGuiBackend();
		~SoftwareImGuiBackend() override;

		void NewFrame(float deltaSeconds) override;
		void Render(ImDrawData* drawData) override;
		void OnEvent(Event& event) override;
		ImTextureID GetTextureID(const Ref<Texture2D>& texture) override;
	private:
		Ref<Texture2D> m_FontTexture;
		// Textures referenced by the frame being built, kept alive until it is drawn.
		std::vector<Ref<Texture2D>> m_FrameTextures;
	};

}
