#pragma once

#include "Slapshot/Core/Timestep.h"
#include "Slapshot/Events/Event.h"
#include "Slapshot/Events/MouseEvent.h"
#include "Slapshot/Renderer/Camera.h"

namespace Slapshot {

	// The editor's 2D view: an orthographic camera that pans and zooms.
	class EditorCamera : public Camera
	{
	public:
		EditorCamera() = default;
		EditorCamera(float viewportWidth, float viewportHeight);

		void OnEvent(Event& e);

		void SetViewportSize(float width, float height);

		const glm::vec2& GetPosition() const { return m_Position; }
		void SetPosition(const glm::vec2& position);

		// World units visible vertically.
		float GetZoom() const { return m_Zoom; }
		void SetZoom(float zoom);

		// Moves the view by a mouse drag of `pixels`.
		void Pan(const glm::vec2& pixels);

		const glm::mat4& GetViewMatrix() const { return m_ViewMatrix; }
		glm::mat4 GetViewProjection() const { return m_Projection * m_ViewMatrix; }

		// Viewport pixel (origin top-left) -> world position on the z = 0 plane, and back.
		glm::vec2 ScreenToWorld(const glm::vec2& pixel) const;
		glm::vec2 WorldToScreen(const glm::vec2& world) const;
	private:
		void Recalculate();
		bool OnMouseScroll(MouseScrolledEvent& e);
	private:
		glm::mat4 m_ViewMatrix = glm::mat4(1.0f);
		glm::vec2 m_Position = { 0.0f, 0.0f };
		float m_Zoom = 10.0f;
		float m_ViewportWidth = 1280.0f, m_ViewportHeight = 720.0f;
	};

}
