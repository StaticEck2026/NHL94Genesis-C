#pragma once

#include "Slapshot/Scene/Components.h"

#include <glm/glm.hpp>

#include <optional>

namespace Slapshot {

	enum class GizmoMode : uint8_t
	{
		None = 0, Translate, Rotate, Scale
	};

	// Which part of the gizmo is grabbed.
	enum class GizmoHandle : uint8_t
	{
		None = 0, Free, AxisX, AxisY
	};

	// The editor's 2D transform gizmo, as pure geometry in world units. The viewport draws it and
	// feeds it mouse positions (converted to world space); it answers which handle is under the
	// mouse and what the transform becomes while dragging.
	class Gizmo2D
	{
	public:
		// Handle length in world units (the viewport scales it with the zoom).
		float Size = 1.0f;
		// Snapping steps, used while snapping is on.
		float TranslateSnap = 0.5f;
		float RotateSnapDegrees = 15.0f;
		float ScaleSnap = 0.25f;

		GizmoHandle HitTest(GizmoMode mode, const TransformComponent& transform, const glm::vec2& mouse) const;

		void BeginDrag(GizmoMode mode, GizmoHandle handle, const TransformComponent& transform, const glm::vec2& mouse);
		// The transform for the mouse at `mouse`; nullopt when no drag is active.
		std::optional<TransformComponent> Drag(const glm::vec2& mouse, bool snap) const;
		void EndDrag();
		bool IsDragging() const { return m_Handle != GizmoHandle::None; }
		GizmoHandle GetActiveHandle() const { return m_Handle; }
	private:
		GizmoMode m_Mode = GizmoMode::None;
		GizmoHandle m_Handle = GizmoHandle::None;
		TransformComponent m_Start;
		glm::vec2 m_MouseStart{ 0.0f };
	};

}
