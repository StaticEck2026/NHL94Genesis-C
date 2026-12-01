#include <doctest/doctest.h>

#include "TestUtils.h"

#include "Slapshot/Physics/PhysicsWorld2D.h"
#include "Slapshot/Scene/Entity.h"
#include "Slapshot/Scene/Scene.h"

using namespace Slapshot;
using namespace Slapshot::Tests;

namespace {

	Entity AddBody(Scene& scene, const std::string& name, glm::vec2 position, Rigidbody2DComponent::BodyType type, glm::vec2 scale = { 1.0f, 1.0f })
	{
		Entity entity = scene.CreateEntity(name);
		auto& transform = entity.GetComponent<TransformComponent>();
		transform.Translation = { position, 0.0f };
		transform.Scale = { scale, 1.0f };
		entity.AddComponent<Rigidbody2DComponent>().Type = type;
		entity.AddComponent<BoxCollider2DComponent>();
		return entity;
	}

	void Simulate(Scene& scene, float seconds)
	{
		int frames = static_cast<int>(seconds * 60.0f + 0.5f);
		for (int i = 0; i < frames; i++)
			scene.UpdateRuntime(1.0f / 60.0f);
	}

}

TEST_CASE("Dynamic bodies fall under gravity and static bodies do not move")
{
	EngineFixture engine;
	Scene scene;
	Entity ball = AddBody(scene, "Ball", { 0.0f, 10.0f }, Rigidbody2DComponent::BodyType::Dynamic);
	Entity wall = AddBody(scene, "Wall", { 5.0f, 10.0f }, Rigidbody2DComponent::BodyType::Static);

	scene.OnRuntimeStart();
	Simulate(scene, 1.0f);

	// Free fall for one second: about g/2 = 4.9 units (the integrator is semi-implicit).
	float fallen = 10.0f - ball.GetComponent<TransformComponent>().Translation.y;
	CHECK(fallen == doctest::Approx(4.9f).epsilon(0.05));
	CHECK(wall.GetComponent<TransformComponent>().Translation.y == 10.0f);
	scene.OnRuntimeStop();
	CHECK(scene.GetPhysicsWorld() == nullptr);
}

TEST_CASE("A falling box comes to rest on the ground")
{
	EngineFixture engine;
	Scene scene;
	Entity box = AddBody(scene, "Box", { 0.0f, 3.0f }, Rigidbody2DComponent::BodyType::Dynamic);
	AddBody(scene, "Ground", { 0.0f, -0.5f }, Rigidbody2DComponent::BodyType::Static, { 20.0f, 1.0f });

	scene.OnRuntimeStart();
	Simulate(scene, 3.0f);

	// Ground top is at y = 0; the box is 1 unit tall.
	CHECK(box.GetComponent<TransformComponent>().Translation.y == doctest::Approx(0.5f).epsilon(0.05));
	CHECK(glm::length(scene.GetPhysicsWorld()->GetLinearVelocity(box)) < 0.05f);
	scene.OnRuntimeStop();
}

TEST_CASE("The simulation advances in fixed steps regardless of frame rate")
{
	PhysicsWorld2D world({ 0.0f, -9.8f });

	CHECK(world.Step(1.0f / 120.0f) == 0);
	CHECK(world.Step(1.0f / 120.0f) == 1);
	CHECK(world.Step(1.0f / 20.0f) == 3);

	// A huge stall is capped rather than simulated in full.
	CHECK(world.Step(10.0f) == PhysicsWorld2D::MaxSubsteps);
	CHECK(world.Step(0.0f) == 0);
	CHECK(world.Step(-1.0f) == 0);
	CHECK(world.Step(std::numeric_limits<float>::quiet_NaN()) == 0);

	SUBCASE("the same game time gives the same result at 30 and 120 frames per second")
	{
		auto fall = [](float frameTime, int frames)
		{
			PhysicsWorld2D physics({ 0.0f, -9.8f });
			TransformComponent transform;
			Rigidbody2DComponent body;
			body.Type = Rigidbody2DComponent::BodyType::Dynamic;
			BoxCollider2DComponent box;
			physics.CreateBody(1, transform, body, &box, nullptr);
			for (int i = 0; i < frames; i++)
				physics.Step(frameTime);
			glm::vec2 position;
			float angle;
			physics.GetTransform(1, position, angle);
			return position.y;
		};
		CHECK(fall(1.0f / 30.0f, 30) == doctest::Approx(fall(1.0f / 120.0f, 120)).epsilon(0.001));
	}
}

TEST_CASE("Forces, impulses and velocities act on bodies")
{
	PhysicsWorld2D world({ 0.0f, 0.0f });
	TransformComponent transform;
	Rigidbody2DComponent body;
	body.Type = Rigidbody2DComponent::BodyType::Dynamic;
	BoxCollider2DComponent box;
	world.CreateBody(7, transform, body, &box, nullptr);

	CHECK(world.HasBody(7));
	// Unit density, 1x1 box.
	CHECK(world.GetMass(7) == doctest::Approx(1.0f));

	world.ApplyLinearImpulse(7, { 2.0f, 0.0f });
	CHECK(world.GetLinearVelocity(7).x == doctest::Approx(2.0f));

	world.SetLinearVelocity(7, { 0.0f, 3.0f });
	world.Step(1.0f);
	glm::vec2 position;
	float angle;
	REQUIRE(world.GetTransform(7, position, angle));
	CHECK(position.y == doctest::Approx(3.0f * PhysicsWorld2D::MaxSubsteps * PhysicsWorld2D::FixedTimestep));

	world.SetAngularVelocity(7, 1.5f);
	CHECK(world.GetAngularVelocity(7) == doctest::Approx(1.5f));

	world.SetTransform(7, { -4.0f, 2.0f }, 0.25f);
	REQUIRE(world.GetTransform(7, position, angle));
	CHECK(position == glm::vec2(-4.0f, 2.0f));
	CHECK(angle == doctest::Approx(0.25f));

	world.SetGravity({ 0.0f, -1.0f });
	CHECK(world.GetGravity() == glm::vec2(0.0f, -1.0f));

	SUBCASE("operations on entities without a body are ignored")
	{
		world.ApplyLinearImpulse(99, { 1.0f, 1.0f });
		world.ApplyForce(99, { 1.0f, 1.0f });
		world.ApplyTorque(99, 1.0f);
		world.ApplyAngularImpulse(99, 1.0f);
		world.SetLinearVelocity(99, { 1.0f, 1.0f });
		world.SetGravityScale(99, 2.0f);
		world.DestroyBody(99);
		CHECK(world.GetLinearVelocity(99) == glm::vec2(0.0f));
		CHECK(world.GetMass(99) == 0.0f);
		CHECK_FALSE(world.GetTransform(99, position, angle));
	}

	world.DestroyBody(7);
	CHECK_FALSE(world.HasBody(7));
}

TEST_CASE("Raycasts report the closest hit and area queries find overlapping bodies")
{
	PhysicsWorld2D world({ 0.0f, 0.0f });
	Rigidbody2DComponent body;
	BoxCollider2DComponent box;

	TransformComponent nearTransform(glm::vec3(5.0f, 0.0f, 0.0f));
	TransformComponent farTransform(glm::vec3(10.0f, 0.0f, 0.0f));
	world.CreateBody(1, nearTransform, body, &box, nullptr);
	world.CreateBody(2, farTransform, body, &box, nullptr);

	RaycastHit2D hit = world.Raycast({ 0.0f, 0.0f }, { 20.0f, 0.0f });
	REQUIRE(hit.Hit);
	CHECK(hit.Entity == 1);
	CHECK(hit.Point.x == doctest::Approx(4.5f));
	CHECK(hit.Normal.x == doctest::Approx(-1.0f));
	CHECK(hit.Fraction == doctest::Approx(4.5f / 20.0f));

	CHECK_FALSE(world.Raycast({ 0.0f, 5.0f }, { 20.0f, 5.0f }).Hit);
	CHECK_FALSE(world.Raycast({ 1.0f, 1.0f }, { 1.0f, 1.0f }).Hit);

	std::vector<EntityHandle> found = world.QueryAABB({ 9.0f, -1.0f }, { 11.0f, 1.0f });
	CHECK(found == std::vector<EntityHandle>{ 2 });
	CHECK(world.QueryAABB({ 100.0f, 100.0f }, { 101.0f, 101.0f }).empty());
	// Corners given in the "wrong" order still work.
	CHECK(world.QueryAABB({ 11.0f, 1.0f }, { 4.0f, -1.0f }).size() == 2);
}

TEST_CASE("Contacts are reported when bodies start and stop touching, including sensors")
{
	PhysicsWorld2D world({ 0.0f, 0.0f });
	Rigidbody2DComponent dynamicBody;
	dynamicBody.Type = Rigidbody2DComponent::BodyType::Dynamic;
	Rigidbody2DComponent staticBody;
	BoxCollider2DComponent box;
	BoxCollider2DComponent sensor;
	sensor.IsSensor = true;

	TransformComponent moverTransform(glm::vec3(-3.0f, 0.0f, 0.0f));
	TransformComponent triggerTransform;
	world.CreateBody(1, moverTransform, dynamicBody, &box, nullptr);
	world.CreateBody(2, triggerTransform, staticBody, &sensor, nullptr);
	world.SetLinearVelocity(1, { 3.0f, 0.0f });

	bool began = false, ended = false;
	float beganAt = 0.0f;
	for (int i = 0; i < 240; i++)
	{
		world.Step(PhysicsWorld2D::FixedTimestep);
		for (const Contact2D& contact : world.ConsumeContacts())
		{
			CHECK(((contact.EntityA == 1 && contact.EntityB == 2) || (contact.EntityA == 2 && contact.EntityB == 1)));
			if (contact.Begin && !began)
			{
				began = true;
				glm::vec2 position;
				float angle;
				world.GetTransform(1, position, angle);
				beganAt = position.x;
			}
			if (!contact.Begin)
				ended = true;
		}
	}

	CHECK(began);
	CHECK(ended);
	// The 1-unit boxes touch when the mover's centre is 1 unit left of the sensor's.
	CHECK(beganAt == doctest::Approx(-1.0f).epsilon(0.1));
	// The sensor did not stop the mover.
	CHECK(world.GetLinearVelocity(1).x == doctest::Approx(3.0f));
	CHECK(world.ConsumeContacts().empty());
}

TEST_CASE("Bodies follow component changes while the scene runs")
{
	EngineFixture engine;
	Scene scene;
	Entity box = AddBody(scene, "Box", { 0.0f, 5.0f }, Rigidbody2DComponent::BodyType::Static);
	scene.OnRuntimeStart();
	PhysicsWorld2D* world = scene.GetPhysicsWorld();
	REQUIRE(world);

	Simulate(scene, 0.5f);
	CHECK(box.GetComponent<TransformComponent>().Translation.y == 5.0f);

	SUBCASE("changing the body type takes effect")
	{
		box.GetComponent<Rigidbody2DComponent>().Type = Rigidbody2DComponent::BodyType::Dynamic;
		scene.MarkPhysicsDirty(box);
		Simulate(scene, 0.5f);
		CHECK(box.GetComponent<TransformComponent>().Translation.y < 5.0f);
	}

	SUBCASE("entities created at run time get bodies")
	{
		Entity spawned = AddBody(scene, "Spawned", { 3.0f, 5.0f }, Rigidbody2DComponent::BodyType::Dynamic);
		Simulate(scene, 0.5f);
		CHECK(world->HasBody(spawned));
		CHECK(spawned.GetComponent<TransformComponent>().Translation.y < 5.0f);
	}

	SUBCASE("removing the rigidbody or destroying the entity removes the body")
	{
		box.RemoveComponent<Rigidbody2DComponent>();
		CHECK_FALSE(world->HasBody(box));

		Entity other = AddBody(scene, "Other", { 0.0f, 0.0f }, Rigidbody2DComponent::BodyType::Dynamic);
		Simulate(scene, 0.1f);
		EntityHandle handle = other;
		CHECK(world->HasBody(handle));
		scene.DestroyEntity(other);
		CHECK_FALSE(world->HasBody(handle));
	}

	SUBCASE("zero-sized colliders do not crash the simulation")
	{
		Entity flat = AddBody(scene, "Flat", { 9.0f, 9.0f }, Rigidbody2DComponent::BodyType::Dynamic, { 0.0f, 0.0f });
		flat.AddComponent<CircleCollider2DComponent>().Radius = 0.0f;
		Simulate(scene, 0.2f);
		CHECK(world->HasBody(flat));
	}

	scene.OnRuntimeStop();
}

TEST_CASE("Simulation mode runs physics without the runtime")
{
	EngineFixture engine;
	Scene scene;
	Entity ball = AddBody(scene, "Ball", { 0.0f, 10.0f }, Rigidbody2DComponent::BodyType::Dynamic);

	scene.OnSimulationStart();
	CHECK_FALSE(scene.IsRunning());
	for (int i = 0; i < 30; i++)
		scene.UpdateSimulation(1.0f / 60.0f);
	CHECK(ball.GetComponent<TransformComponent>().Translation.y < 10.0f);
	CHECK(scene.GetScriptEngine() == nullptr);
	scene.OnSimulationStop();
	CHECK(scene.GetPhysicsWorld() == nullptr);
}
