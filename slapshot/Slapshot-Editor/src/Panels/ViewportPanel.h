#pragma once

#include "EditorContext.h"
#include "Gizmo2D.h"
#include "ImGui/ImGuiLayer.h"
#include "Panels/TilemapPanel.h"

namespace Slapshot {

	// The scene view: the rendered scene, the toolbar, camera navigation, picking, the
	// transform gizmo and tile painting.
	class ViewportPanel
	{
	public:
		ViewportPanel(EditorContext& context, ImGuiLayer& imgui, TileBrush& brush)
			: m_Context(context), m_ImGui(imgui), m_Brush(brush)
		{
		}

		void OnImGuiRender();

		GizmoMode GetGizmoMode() const { return m_GizmoMode; }
		void SetGizmoMode(GizmoMode mode) { m_GizmoMode = mode; }
		bool IsHovered() const { return m_Hovered; }
	private:
		void DrawToolbar();
		void HandleCamera(const ImVec2& origin);
		bool HandleGizmo(const ImVec2& origin);
		bool HandleTilePainting(const ImVec2& origin);
		glm::vec2 ToWorld(const ImVec2& screen, const ImVec2& origin) const;
		ImVec2 ToScreen(const glm::vec2& world, const ImVec2& origin) const;
	private:
		EditorContext& m_Context;
		ImGuiLayer& m_ImGui;
		TileBrush& m_Brush;
		Gizmo2D m_Gizmo;
		GizmoMode m_GizmoMode = GizmoMode::Translate;
		bool m_Hovered = false;
		bool m_Snap = false;
	};

}
