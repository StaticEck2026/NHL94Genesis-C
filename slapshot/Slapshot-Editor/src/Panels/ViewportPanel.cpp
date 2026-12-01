#include "Panels/ViewportPanel.h"

#include "TilemapTools.h"

#include <imgui.h>

#include <cmath>
#include <numbers>

namespace Slapshot {

	glm::vec2 ViewportPanel::ToWorld(const ImVec2& screen, const ImVec2& origin) const
	{
		return m_Context.GetEditorCamera().ScreenToWorld({ screen.x - origin.x, screen.y - origin.y });
	}

	ImVec2 ViewportPanel::ToScreen(const glm::vec2& world, const ImVec2& origin) const
	{
		glm::vec2 screen = m_Context.GetEditorCamera().WorldToScreen(world);
		return ImVec2(origin.x + screen.x, origin.y + screen.y);
	}

	void ViewportPanel::DrawToolbar()
	{
		SceneState state = m_Context.GetSceneState();
		if (state == SceneState::Edit)
		{
			if (ImGui::Button("Play"))
				m_Context.Play();
			ImGui::SameLine();
			if (ImGui::Button("Simulate"))
				m_Context.Simulate();
		}
		else
		{
			if (ImGui::Button("Stop"))
				m_Context.Stop();
			ImGui::SameLine();
			bool paused = m_Context.IsPaused();
			if (ImGui::Button(paused ? "Resume" : "Pause"))
				m_Context.SetPaused(!paused);
			ImGui::SameLine();
			ImGui::BeginDisabled(!paused);
			if (ImGui::Button("Step"))
				m_Context.Step(1, 1.0f / 60.0f);
			ImGui::EndDisabled();
		}

		ImGui::SameLine();
		ImGui::TextDisabled("|");
		const std::pair<const char*, GizmoMode> modes[] = {
			{ "Select (Q)", GizmoMode::None }, { "Move (W)", GizmoMode::Translate }, { "Rotate (E)", GizmoMode::Rotate }, { "Scale (R)", GizmoMode::Scale }
		};
		for (const auto& [label, mode] : modes)
		{
			ImGui::SameLine();
			if (ImGui::RadioButton(label, m_GizmoMode == mode))
				m_GizmoMode = mode;
		}
		ImGui::SameLine();
		ImGui::Checkbox("Snap", &m_Snap);
		ImGui::SameLine();
		ImGui::Checkbox("Colliders", &m_Context.ShowColliders);
	}

	void ViewportPanel::HandleCamera(const ImVec2& origin)
	{
		(void)origin;
		ImGuiIO& io = ImGui::GetIO();
		EditorCamera& camera = m_Context.GetEditorCamera();
		if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle) || ImGui::IsMouseDragging(ImGuiMouseButton_Right))
			camera.Pan({ io.MouseDelta.x, io.MouseDelta.y });
		if (io.MouseWheel != 0.0f)
			camera.SetZoom(camera.GetZoom() * (1.0f - io.MouseWheel * 0.1f));
	}

	bool ViewportPanel::HandleGizmo(const ImVec2& origin)
	{
		Entity entity = m_Context.GetSelectedEntity();
		if (!entity || m_GizmoMode == GizmoMode::None || m_Context.GetSceneState() == SceneState::Play)
		{
			m_Gizmo.EndDrag();
			return false;
		}

		auto& transform = entity.GetComponent<TransformComponent>();
		// Handles are a fixed size on screen: 80 pixels.
		m_Gizmo.Size = 80.0f * m_Context.GetEditorCamera().GetZoom() / static_cast<float>(m_Context.GetViewportHeight());
		glm::vec2 mouse = ToWorld(ImGui::GetMousePos(), origin);
		bool snap = m_Snap || ImGui::GetIO().KeyCtrl;

		GizmoHandle hovered = m_Gizmo.IsDragging() ? m_Gizmo.GetActiveHandle() : m_Gizmo.HitTest(m_GizmoMode, transform, mouse);
		if (!m_Gizmo.IsDragging() && hovered != GizmoHandle::None && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsWindowHovered())
			m_Gizmo.BeginDrag(m_GizmoMode, hovered, transform, mouse);
		if (m_Gizmo.IsDragging())
		{
			if (auto result = m_Gizmo.Drag(mouse, snap))
			{
				transform = *result;
				m_Context.GetActiveScene()->MarkPhysicsDirty(entity);
			}
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
				m_Gizmo.EndDrag();
		}

		// Draw it.
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		glm::vec2 center(transform.Translation);
		ImVec2 centerScreen = ToScreen(center, origin);
		auto color = [&](GizmoHandle handle, ImU32 base) { return hovered == handle ? IM_COL32(255, 255, 0, 255) : base; };
		if (m_GizmoMode == GizmoMode::Rotate)
		{
			drawList->AddCircle(centerScreen, 80.0f, color(GizmoHandle::Free, IM_COL32(80, 160, 255, 255)), 64, 2.5f);
		}
		else
		{
			float angle = m_GizmoMode == GizmoMode::Scale ? transform.Rotation.z : 0.0f;
			glm::vec2 axisX(std::cos(angle), std::sin(angle));
			glm::vec2 axisY(-axisX.y, axisX.x);
			ImVec2 endX = ToScreen(center + axisX * m_Gizmo.Size, origin);
			ImVec2 endY = ToScreen(center + axisY * m_Gizmo.Size, origin);
			drawList->AddLine(centerScreen, endX, color(GizmoHandle::AxisX, IM_COL32(230, 60, 60, 255)), 3.0f);
			drawList->AddLine(centerScreen, endY, color(GizmoHandle::AxisY, IM_COL32(60, 200, 60, 255)), 3.0f);
			float knob = m_GizmoMode == GizmoMode::Scale ? 6.0f : 5.0f;
			drawList->AddRectFilled(ImVec2(endX.x - knob, endX.y - knob), ImVec2(endX.x + knob, endX.y + knob), color(GizmoHandle::AxisX, IM_COL32(230, 60, 60, 255)));
			drawList->AddRectFilled(ImVec2(endY.x - knob, endY.y - knob), ImVec2(endY.x + knob, endY.y + knob), color(GizmoHandle::AxisY, IM_COL32(60, 200, 60, 255)));
			drawList->AddRect(ImVec2(centerScreen.x - 8.0f, centerScreen.y - 8.0f), ImVec2(centerScreen.x + 8.0f, centerScreen.y + 8.0f), color(GizmoHandle::Free, IM_COL32(255, 255, 255, 255)), 0.0f, 0, 2.0f);
		}
		return hovered != GizmoHandle::None || m_Gizmo.IsDragging();
	}

	bool ViewportPanel::HandleTilePainting(const ImVec2& origin)
	{
		Entity entity = m_Context.GetSelectedEntity();
		TilemapComponent* tilemap = entity ? entity.TryGetComponent<TilemapComponent>() : nullptr;
		if (!m_Brush.Painting || !tilemap || m_Brush.Layer >= tilemap->Layers.size() || !ImGui::IsWindowHovered())
			return false;

		bool paint = ImGui::IsMouseDown(ImGuiMouseButton_Left);
		bool erase = ImGui::IsMouseDown(ImGuiMouseButton_Right);
		auto cell = TilemapCellAt(entity.GetComponent<TransformComponent>(), *tilemap, m_Brush.Layer, ToWorld(ImGui::GetMousePos(), origin));
		if (cell && (paint || erase))
			tilemap->Layers[m_Brush.Layer].SetTile(cell->x, cell->y, paint ? m_Brush.GetTileValue() : Tile::Empty);
		return true;
	}

	void ViewportPanel::OnImGuiRender()
	{
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
		ImGui::Begin("Viewport");
		DrawToolbar();

		ImVec2 available = ImGui::GetContentRegionAvail();
		uint32_t width = static_cast<uint32_t>(std::max(available.x, 1.0f));
		uint32_t height = static_cast<uint32_t>(std::max(available.y, 1.0f));
		if (width != m_Context.GetViewportWidth() || height != m_Context.GetViewportHeight())
			m_Context.ResizeViewport(width, height);

		ImVec2 origin = ImGui::GetCursorScreenPos();
		ImGui::Image(m_ImGui.GetTextureID(m_Context.GetFramebuffer()->GetColorAttachment()), ImVec2(static_cast<float>(width), static_cast<float>(height)));
		m_Hovered = ImGui::IsItemHovered();

		bool editing = m_Context.GetSceneState() != SceneState::Play;
		if (editing)
		{
			if (m_Hovered)
			{
				HandleCamera(origin);
				if (!ImGui::GetIO().WantTextInput)
				{
					if (ImGui::IsKeyPressed(ImGuiKey_Q)) m_GizmoMode = GizmoMode::None;
					if (ImGui::IsKeyPressed(ImGuiKey_W)) m_GizmoMode = GizmoMode::Translate;
					if (ImGui::IsKeyPressed(ImGuiKey_E)) m_GizmoMode = GizmoMode::Rotate;
					if (ImGui::IsKeyPressed(ImGuiKey_R)) m_GizmoMode = GizmoMode::Scale;
				}
			}

			bool tileTool = HandleTilePainting(origin);
			bool gizmoActive = !tileTool && HandleGizmo(origin);
			if (m_Hovered && !tileTool && !gizmoActive && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			{
				ImVec2 mouse = ImGui::GetMousePos();
				m_Context.SetSelectedEntity(m_Context.PickEntity(static_cast<int>(mouse.x - origin.x), static_cast<int>(mouse.y - origin.y)));
			}
		}

		ImGui::End();
		ImGui::PopStyleVar();
	}

}
