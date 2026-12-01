#pragma once

#include "EditorContext.h"
#include "ImGui/ImGuiLayer.h"

namespace Slapshot {

	// The brush for painting tiles into the selected entity's tilemap in the viewport.
	struct TileBrush
	{
		bool Painting = false;
		uint32_t Layer = 0;
		uint32_t Tile = 0;
		uint32_t PaletteRow = 0;
		bool FlipX = false;
		bool FlipY = false;
		bool Priority = false;

		uint32_t GetTileValue() const { return Tile::Make(Tile, FlipX, FlipY, Priority, PaletteRow); }
	};

	class TilemapPanel
	{
	public:
		TilemapPanel(EditorContext& context, ImGuiLayer& imgui)
			: m_Context(context), m_ImGui(imgui)
		{
		}

		void OnImGuiRender();
		TileBrush& GetBrush() { return m_Brush; }
	private:
		EditorContext& m_Context;
		ImGuiLayer& m_ImGui;
		TileBrush m_Brush;
	};

}
