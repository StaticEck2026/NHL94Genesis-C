#include "Slapshot/Renderer/EditorCamera.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>

namespace Slapshot {

	namespace {

		constexpr float c_MinZoom = 0.01f;
		constexpr float c_MaxZoom = 100000.0f;

	}

	EditorCamera::EditorCamera(float viewportWidth, float viewportHeight)
		: m_ViewportWidth(viewportWidth), m_ViewportHeight(viewportHeight)
	{
		Recalculate();
	}

	void EditorCamera::SetViewportSize(float width, float height)
	{
		if (width <= 0.0f || height <= 0.0f)
			return;
		m_ViewportWidth = width;
		m_ViewportHeight = height;
		Recalculate();
	}

	void EditorCamera::SetPosition(const glm::vec2& position)
	{
		m_Position = position;
		Recalculate();
	}

	void EditorCamera::SetZoom(float zoom)
	{
		m_Zoom = std::clamp(zoom, c_MinZoom, c_MaxZoom);
		Recalculate();
	}

	void EditorCamera::Pan(const glm::vec2& pixels)
	{
		float unitsPerPixel = m_Zoom / m_ViewportHeight;
		// Dragging right moves the world right, so the camera moves left; screen y points down.
		m_Position.x -= pixels.x * unitsPerPixel;
		m_Position.y += pixels.y * unitsPerPixel;
		Recalculate();
	}

	void EditorCamera::Recalculate()
	{
		float aspect = m_ViewportWidth / m_ViewportHeight;
		float halfHeight = m_Zoom * 0.5f;
		float halfWidth = halfHeight * aspect;
		m_Projection = glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, -1000.0f, 1000.0f);
		m_ViewMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(-m_Position, 0.0f));
	}

	glm::vec2 EditorCamera::ScreenToWorld(const glm::vec2& pixel) const
	{
		float unitsPerPixel = m_Zoom / m_ViewportHeight;
		return {
			m_Position.x + (pixel.x - m_ViewportWidth * 0.5f) * unitsPerPixel,
			m_Position.y - (pixel.y - m_ViewportHeight * 0.5f) * unitsPerPixel
		};
	}

	glm::vec2 EditorCamera::WorldToScreen(const glm::vec2& world) const
	{
		float pixelsPerUnit = m_ViewportHeight / m_Zoom;
		return {
			(world.x - m_Position.x) * pixelsPerUnit + m_ViewportWidth * 0.5f,
			-(world.y - m_Position.y) * pixelsPerUnit + m_ViewportHeight * 0.5f
		};
	}

	void EditorCamera::OnEvent(Event& e)
	{
		EventDispatcher dispatcher(e);
		dispatcher.Dispatch<MouseScrolledEvent>(SS_BIND_EVENT_FN(EditorCamera::OnMouseScroll));
	}

	bool EditorCamera::OnMouseScroll(MouseScrolledEvent& e)
	{
		// Each scroll step changes the visible height by 10%.
		SetZoom(m_Zoom * (1.0f - e.GetYOffset() * 0.1f));
		return false;
	}

}
