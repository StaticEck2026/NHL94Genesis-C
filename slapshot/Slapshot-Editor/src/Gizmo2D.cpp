#include "Gizmo2D.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Slapshot {

	namespace {

		float Snap(float value, float step)
		{
			return step > 0.0f ? std::round(value / step) * step : value;
		}

		// Distance from point p to the segment a-b.
		float DistanceToSegment(glm::vec2 p, glm::vec2 a, glm::vec2 b)
		{
			glm::vec2 ab = b - a;
			float t = glm::dot(p - a, ab) / std::max(glm::dot(ab, ab), 1e-12f);
			t = std::clamp(t, 0.0f, 1.0f);
			return glm::length(p - (a + ab * t));
		}

	}

	GizmoHandle Gizmo2D::HitTest(GizmoMode mode, const TransformComponent& transform, const glm::vec2& mouse) const
	{
		if (mode == GizmoMode::None)
			return GizmoHandle::None;

		glm::vec2 origin(transform.Translation);
		float tolerance = Size * 0.12f;

		if (mode == GizmoMode::Rotate)
		{
			// A ring of radius Size around the origin.
			return std::abs(glm::distance(mouse, origin) - Size) <= tolerance ? GizmoHandle::Free : GizmoHandle::None;
		}

		// The centre square moves (or scales) freely; the axes constrain to one direction. The
		// axes follow the entity's rotation for scaling, the world's for translation.
		if (std::abs(mouse.x - origin.x) <= tolerance * 1.5f && std::abs(mouse.y - origin.y) <= tolerance * 1.5f)
			return GizmoHandle::Free;

		float angle = mode == GizmoMode::Scale ? transform.Rotation.z : 0.0f;
		glm::vec2 axisX(std::cos(angle), std::sin(angle));
		glm::vec2 axisY(-axisX.y, axisX.x);
		if (DistanceToSegment(mouse, origin, origin + axisX * Size) <= tolerance)
			return GizmoHandle::AxisX;
		if (DistanceToSegment(mouse, origin, origin + axisY * Size) <= tolerance)
			return GizmoHandle::AxisY;
		return GizmoHandle::None;
	}

	void Gizmo2D::BeginDrag(GizmoMode mode, GizmoHandle handle, const TransformComponent& transform, const glm::vec2& mouse)
	{
		m_Mode = mode;
		m_Handle = handle;
		m_Start = transform;
		m_MouseStart = mouse;
	}

	void Gizmo2D::EndDrag()
	{
		m_Mode = GizmoMode::None;
		m_Handle = GizmoHandle::None;
	}

	std::optional<TransformComponent> Gizmo2D::Drag(const glm::vec2& mouse, bool snap) const
	{
		if (m_Handle == GizmoHandle::None)
			return std::nullopt;

		TransformComponent result = m_Start;
		glm::vec2 origin(m_Start.Translation);
		glm::vec2 delta = mouse - m_MouseStart;

		switch (m_Mode)
		{
			case GizmoMode::Translate:
			{
				if (m_Handle == GizmoHandle::AxisX)
					delta.y = 0.0f;
				else if (m_Handle == GizmoHandle::AxisY)
					delta.x = 0.0f;
				glm::vec2 position = origin + delta;
				if (snap)
					position = { Snap(position.x, TranslateSnap), Snap(position.y, TranslateSnap) };
				result.Translation = { position, m_Start.Translation.z };
				break;
			}
			case GizmoMode::Rotate:
			{
				glm::vec2 from = m_MouseStart - origin;
				glm::vec2 to = mouse - origin;
				if (glm::length(from) < 1e-6f || glm::length(to) < 1e-6f)
					break;
				float angle = m_Start.Rotation.z + (std::atan2(to.y, to.x) - std::atan2(from.y, from.x));
				// Keep the angle in (-pi, pi].
				angle = std::remainder(angle, 2.0f * std::numbers::pi_v<float>);
				if (snap)
					angle = glm::radians(Snap(glm::degrees(angle), RotateSnapDegrees));
				result.Rotation.z = angle;
				break;
			}
			case GizmoMode::Scale:
			{
				// Mouse movement along the entity's own axes, one handle length = double size.
				float angle = m_Start.Rotation.z;
				glm::vec2 axisX(std::cos(angle), std::sin(angle));
				glm::vec2 axisY(-axisX.y, axisX.x);
				float factorX = 1.0f + glm::dot(delta, axisX) / std::max(Size, 1e-6f);
				float factorY = 1.0f + glm::dot(delta, axisY) / std::max(Size, 1e-6f);
				if (m_Handle == GizmoHandle::Free)
				{
					// Uniform: the larger movement wins.
					float factor = 1.0f + (glm::dot(delta, axisX + axisY) * 0.5f) / std::max(Size, 1e-6f);
					factorX = factorY = factor;
				}
				else if (m_Handle == GizmoHandle::AxisX)
				{
					factorY = 1.0f;
				}
				else
				{
					factorX = 1.0f;
				}
				glm::vec2 scale(m_Start.Scale.x * factorX, m_Start.Scale.y * factorY);
				if (snap)
					scale = { Snap(scale.x, ScaleSnap), Snap(scale.y, ScaleSnap) };
				result.Scale = { scale, m_Start.Scale.z };
				break;
			}
			case GizmoMode::None:
				break;
		}
		return result;
	}

}
