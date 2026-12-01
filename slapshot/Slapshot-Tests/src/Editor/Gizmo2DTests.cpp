#ifdef SS_HAS_EDITOR

#include <doctest/doctest.h>

#include "Gizmo2D.h"

#include <numbers>

using namespace Slapshot;

TEST_CASE("The 2D gizmo finds handles under the mouse")
{
	Gizmo2D gizmo;
	gizmo.Size = 2.0f;
	TransformComponent transform(glm::vec3(1.0f, 1.0f, 0.0f));

	CHECK(gizmo.HitTest(GizmoMode::Translate, transform, { 1.0f, 1.0f }) == GizmoHandle::Free);
	CHECK(gizmo.HitTest(GizmoMode::Translate, transform, { 2.5f, 1.05f }) == GizmoHandle::AxisX);
	CHECK(gizmo.HitTest(GizmoMode::Translate, transform, { 1.05f, 2.5f }) == GizmoHandle::AxisY);
	CHECK(gizmo.HitTest(GizmoMode::Translate, transform, { 4.0f, 4.0f }) == GizmoHandle::None);
	CHECK(gizmo.HitTest(GizmoMode::Rotate, transform, { 3.0f, 1.0f }) == GizmoHandle::Free);
	CHECK(gizmo.HitTest(GizmoMode::Rotate, transform, { 1.5f, 1.0f }) == GizmoHandle::None);
	CHECK(gizmo.HitTest(GizmoMode::None, transform, { 1.0f, 1.0f }) == GizmoHandle::None);

	// Scale handles follow the entity's rotation.
	transform.Rotation.z = std::numbers::pi_v<float> / 2.0f;
	CHECK(gizmo.HitTest(GizmoMode::Scale, transform, { 1.0f, 2.5f }) == GizmoHandle::AxisX);
}

TEST_CASE("Dragging the gizmo translates, rotates and scales, with snapping")
{
	Gizmo2D gizmo;
	gizmo.Size = 1.0f;
	TransformComponent transform(glm::vec3(0.0f, 0.0f, 3.0f));
	CHECK_FALSE(gizmo.Drag({ 1.0f, 1.0f }, false));

	gizmo.BeginDrag(GizmoMode::Translate, GizmoHandle::Free, transform, { 0.0f, 0.0f });
	CHECK(gizmo.Drag({ 1.3f, -0.7f }, false)->Translation == glm::vec3(1.3f, -0.7f, 3.0f));
	CHECK(gizmo.Drag({ 1.3f, -0.7f }, true)->Translation == glm::vec3(1.5f, -0.5f, 3.0f));
	gizmo.EndDrag();

	gizmo.BeginDrag(GizmoMode::Translate, GizmoHandle::AxisX, transform, { 0.0f, 0.0f });
	CHECK(gizmo.Drag({ 2.0f, 5.0f }, false)->Translation == glm::vec3(2.0f, 0.0f, 3.0f));
	gizmo.EndDrag();

	gizmo.BeginDrag(GizmoMode::Rotate, GizmoHandle::Free, transform, { 1.0f, 0.0f });
	CHECK(gizmo.Drag({ 0.0f, 1.0f }, false)->Rotation.z == doctest::Approx(std::numbers::pi / 2.0));
	CHECK(glm::degrees(gizmo.Drag({ 0.95f, 0.31f }, true)->Rotation.z) == doctest::Approx(15.0f));
	gizmo.EndDrag();

	transform.Scale = { 2.0f, 2.0f, 1.0f };
	gizmo.BeginDrag(GizmoMode::Scale, GizmoHandle::AxisX, transform, { 0.0f, 0.0f });
	CHECK(gizmo.Drag({ 1.0f, 0.0f }, false)->Scale == glm::vec3(4.0f, 2.0f, 1.0f));
	gizmo.EndDrag();
	gizmo.BeginDrag(GizmoMode::Scale, GizmoHandle::Free, transform, { 0.0f, 0.0f });
	glm::vec3 uniform = gizmo.Drag({ 0.5f, 0.5f }, false)->Scale;
	CHECK(uniform.x == doctest::Approx(3.0f));
	CHECK(uniform.y == doctest::Approx(3.0f));
	CHECK(gizmo.IsDragging());
	gizmo.EndDrag();
	CHECK_FALSE(gizmo.IsDragging());
}

#endif

#ifdef SS_HAS_EDITOR

#include "TilemapTools.h"

TEST_CASE("Tilemap cells are found from world positions, with transform, scroll and wrap")
{
	TransformComponent transform(glm::vec3(10.0f, 5.0f, 0.0f));
	TilemapComponent tilemap;
	tilemap.TileWidth = 8;
	tilemap.TileHeight = 8;
	tilemap.PixelsPerUnit = 8.0f;
	tilemap.Layers.emplace_back();
	tilemap.Layers[0].Resize(4, 3);

	// The map's top-left corner is at (10, 5); one tile is one world unit; rows go down.
	CHECK(TilemapCellAt(transform, tilemap, 0, { 10.5f, 4.5f }) == glm::uvec2(0, 0));
	CHECK(TilemapCellAt(transform, tilemap, 0, { 13.5f, 2.5f }) == glm::uvec2(3, 2));
	CHECK_FALSE(TilemapCellAt(transform, tilemap, 0, { 9.5f, 4.5f }));
	CHECK_FALSE(TilemapCellAt(transform, tilemap, 0, { 14.5f, 4.5f }));
	CHECK_FALSE(TilemapCellAt(transform, tilemap, 1, { 10.5f, 4.5f }));

	tilemap.Layers[0].Scroll = { 8.0f, 0.0f };
	CHECK(TilemapCellAt(transform, tilemap, 0, { 10.5f, 4.5f }) == glm::uvec2(1, 0));
	tilemap.Layers[0].Wrap = true;
	CHECK(TilemapCellAt(transform, tilemap, 0, { 13.5f, 4.5f }) == glm::uvec2(0, 0));
	// Local x -3.5 is pixel -28 + 8 (scroll) = -20: column -3, which wraps to 1.
	CHECK(TilemapCellAt(transform, tilemap, 0, { 6.5f, 4.5f }) == glm::uvec2(1, 0));

	transform.Scale = { 2.0f, 2.0f, 1.0f };
	tilemap.Layers[0].Scroll = { 0.0f, 0.0f };
	CHECK(TilemapCellAt(transform, tilemap, 0, { 11.5f, 4.5f }) == glm::uvec2(0, 0));
	CHECK(TilemapCellAt(transform, tilemap, 0, { 12.5f, 4.5f }) == glm::uvec2(1, 0));
}

#endif
