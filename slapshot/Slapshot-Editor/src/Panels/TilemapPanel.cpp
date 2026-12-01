#include "Panels/TilemapPanel.h"

#include "Panels/EditorUI.h"

#include <imgui.h>

namespace Slapshot {

	void TilemapPanel::OnImGuiRender()
	{
		ImGui::Begin("Tilemap");

		Entity entity = m_Context.GetSelectedEntity();
		TilemapComponent* tilemap = entity ? entity.TryGetComponent<TilemapComponent>() : nullptr;
		if (!tilemap)
		{
			m_Brush.Painting = false;
			UI::HelpText("Select an entity with a Tilemap component to paint tiles.");
			ImGui::End();
			return;
		}

		m_Context.GetActiveScene()->ResolveAssets(entity);
		if (tilemap->Layers.empty())
		{
			if (ImGui::Button("Add a 32 x 32 layer"))
			{
				tilemap->Layers.emplace_back();
				tilemap->Layers.back().Resize(32, 32);
			}
			ImGui::End();
			return;
		}

		ImGui::Checkbox("Paint in viewport (left: paint, right: erase)", &m_Brush.Painting);
		int layer = static_cast<int>(std::min<size_t>(m_Brush.Layer, tilemap->Layers.size() - 1));
		if (ImGui::SliderInt("Layer", &layer, 0, static_cast<int>(tilemap->Layers.size()) - 1))
			m_Brush.Layer = static_cast<uint32_t>(layer);
		m_Brush.Layer = static_cast<uint32_t>(layer);
		ImGui::Checkbox("Flip X", &m_Brush.FlipX);
		ImGui::SameLine();
		ImGui::Checkbox("Flip Y", &m_Brush.FlipY);
		ImGui::SameLine();
		ImGui::Checkbox("Priority", &m_Brush.Priority);
		int paletteRow = static_cast<int>(m_Brush.PaletteRow);
		if (ImGui::SliderInt("Palette row", &paletteRow, 0, 15))
			m_Brush.PaletteRow = static_cast<uint32_t>(paletteRow);

		const Ref<Texture2D>& tileset = tilemap->Tileset;
		if (!tileset || tileset->GetSpecification().Format != ImageFormat::RGBA8)
		{
			UI::HelpText(tileset ? "Indexed tilesets are picked by number:" : "Set TilesetPath to choose tiles from a picture:");
			int tile = static_cast<int>(m_Brush.Tile);
			if (ImGui::InputInt("Tile", &tile))
				m_Brush.Tile = static_cast<uint32_t>(std::max(tile, 0));
			ImGui::End();
			return;
		}

		// The tileset, magnified, with the chosen tile outlined; click to choose.
		uint32_t columns = std::max(1u, tileset->GetWidth() / tilemap->TileWidth);
		uint32_t rows = std::max(1u, tileset->GetHeight() / tilemap->TileHeight);
		float zoom = std::max(1.0f, std::floor(ImGui::GetContentRegionAvail().x / static_cast<float>(tileset->GetWidth())));
		ImVec2 size(static_cast<float>(tileset->GetWidth()) * zoom, static_cast<float>(tileset->GetHeight()) * zoom);
		ImVec2 origin = ImGui::GetCursorScreenPos();
		ImGui::Image(m_ImGui.GetTextureID(tileset), size);
		if (ImGui::IsItemClicked())
		{
			ImVec2 mouse = ImGui::GetMousePos();
			uint32_t column = static_cast<uint32_t>((mouse.x - origin.x) / (static_cast<float>(tilemap->TileWidth) * zoom));
			uint32_t row = static_cast<uint32_t>((mouse.y - origin.y) / (static_cast<float>(tilemap->TileHeight) * zoom));
			if (column < columns && row < rows)
				m_Brush.Tile = row * columns + column;
		}
		float tileWidth = static_cast<float>(tilemap->TileWidth) * zoom, tileHeight = static_cast<float>(tilemap->TileHeight) * zoom;
		ImVec2 selected(origin.x + static_cast<float>(m_Brush.Tile % columns) * tileWidth, origin.y + static_cast<float>(m_Brush.Tile / columns) * tileHeight);
		ImGui::GetWindowDrawList()->AddRect(selected, ImVec2(selected.x + tileWidth, selected.y + tileHeight), IM_COL32(255, 160, 0, 255), 0.0f, 0, 2.0f);
		ImGui::Text("Tile %u", m_Brush.Tile);

		ImGui::End();
	}

}
