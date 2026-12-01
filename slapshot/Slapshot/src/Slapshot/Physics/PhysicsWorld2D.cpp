#include "Slapshot/Physics/PhysicsWorld2D.h"

#if defined(__GNUC__)
	#pragma GCC diagnostic push
	#pragma GCC diagnostic ignored "-Wpedantic"
	#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include <box2d/b2_body.h>
#include <box2d/b2_circle_shape.h>
#include <box2d/b2_contact.h>
#include <box2d/b2_fixture.h>
#include <box2d/b2_polygon_shape.h>
#include <box2d/b2_world.h>
#include <box2d/b2_world_callbacks.h>
#if defined(__GNUC__)
	#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace Slapshot {

	namespace {

		b2BodyType ToBox2DBodyType(Rigidbody2DComponent::BodyType bodyType)
		{
			switch (bodyType)
			{
				case Rigidbody2DComponent::BodyType::Static:    return b2_staticBody;
				case Rigidbody2DComponent::BodyType::Dynamic:   return b2_dynamicBody;
				case Rigidbody2DComponent::BodyType::Kinematic: return b2_kinematicBody;
			}

			SS_CORE_ASSERT(false, "Unknown body type");
			return b2_staticBody;
		}

		// Box2D asserts on degenerate shapes; keep every dimension strictly positive.
		constexpr float c_MinShapeSize = 0.001f;

		EntityHandle GetEntity(b2Fixture* fixture)
		{
			return static_cast<EntityHandle>(fixture->GetBody()->GetUserData().pointer);
		}

		class ContactListener : public b2ContactListener
		{
		public:
			void BeginContact(b2Contact* contact) override
			{
				Contacts.push_back({ GetEntity(contact->GetFixtureA()), GetEntity(contact->GetFixtureB()), true });
			}

			void EndContact(b2Contact* contact) override
			{
				Contacts.push_back({ GetEntity(contact->GetFixtureA()), GetEntity(contact->GetFixtureB()), false });
			}

			std::vector<Contact2D> Contacts;
		};

		class ClosestRaycastCallback : public b2RayCastCallback
		{
		public:
			float ReportFixture(b2Fixture* fixture, const b2Vec2& point, const b2Vec2& normal, float fraction) override
			{
				Result.Hit = true;
				Result.Entity = GetEntity(fixture);
				Result.Point = { point.x, point.y };
				Result.Normal = { normal.x, normal.y };
				Result.Fraction = fraction;
				// Clip the ray to this hit so only closer fixtures are reported afterwards.
				return fraction;
			}

			RaycastHit2D Result;
		};

		class AABBQueryCallback : public b2QueryCallback
		{
		public:
			bool ReportFixture(b2Fixture* fixture) override
			{
				EntityHandle entity = GetEntity(fixture);
				if (std::find(Entities.begin(), Entities.end(), entity) == Entities.end())
					Entities.push_back(entity);
				return true;
			}

			std::vector<EntityHandle> Entities;
		};

	}

	struct PhysicsWorld2D::Impl
	{
		explicit Impl(const glm::vec2& gravity)
			: World({ gravity.x, gravity.y })
		{
			World.SetContactListener(&Listener);
		}

		b2Body* Find(EntityHandle entity) const
		{
			auto it = Bodies.find(entity);
			return it != Bodies.end() ? it->second : nullptr;
		}

		b2World World;
		ContactListener Listener;
		std::unordered_map<EntityHandle, b2Body*> Bodies;
		// Double precision so long sessions do not lose sub-step time.
		double Accumulator = 0.0;
	};

	PhysicsWorld2D::PhysicsWorld2D(const glm::vec2& gravity)
		: m_Impl(CreateScope<Impl>(gravity))
	{
	}

	PhysicsWorld2D::~PhysicsWorld2D() = default;

	void PhysicsWorld2D::CreateBody(EntityHandle entity, const TransformComponent& transform, const Rigidbody2DComponent& rigidbody,
		const BoxCollider2DComponent* box, const CircleCollider2DComponent* circle)
	{
		DestroyBody(entity);

		b2BodyDef bodyDef;
		bodyDef.type = ToBox2DBodyType(rigidbody.Type);
		bodyDef.position.Set(transform.Translation.x, transform.Translation.y);
		bodyDef.angle = transform.Rotation.z;
		bodyDef.fixedRotation = rigidbody.FixedRotation;
		bodyDef.gravityScale = rigidbody.GravityScale;
		bodyDef.linearDamping = rigidbody.LinearDamping;
		bodyDef.angularDamping = rigidbody.AngularDamping;
		bodyDef.bullet = rigidbody.Bullet;
		bodyDef.userData.pointer = static_cast<uintptr_t>(entity);

		b2Body* body = m_Impl->World.CreateBody(&bodyDef);
		m_Impl->Bodies[entity] = body;

		if (box)
		{
			float halfWidth = std::max(std::abs(box->Size.x * transform.Scale.x), c_MinShapeSize);
			float halfHeight = std::max(std::abs(box->Size.y * transform.Scale.y), c_MinShapeSize);

			b2PolygonShape boxShape;
			boxShape.SetAsBox(halfWidth, halfHeight, b2Vec2(box->Offset.x, box->Offset.y), 0.0f);

			b2FixtureDef fixtureDef;
			fixtureDef.shape = &boxShape;
			fixtureDef.density = box->Density;
			fixtureDef.friction = box->Friction;
			fixtureDef.restitution = box->Restitution;
			fixtureDef.restitutionThreshold = box->RestitutionThreshold;
			fixtureDef.isSensor = box->IsSensor;
			body->CreateFixture(&fixtureDef);
		}

		if (circle)
		{
			b2CircleShape circleShape;
			circleShape.m_p.Set(circle->Offset.x, circle->Offset.y);
			circleShape.m_radius = std::max(std::abs(transform.Scale.x * circle->Radius), c_MinShapeSize);

			b2FixtureDef fixtureDef;
			fixtureDef.shape = &circleShape;
			fixtureDef.density = circle->Density;
			fixtureDef.friction = circle->Friction;
			fixtureDef.restitution = circle->Restitution;
			fixtureDef.restitutionThreshold = circle->RestitutionThreshold;
			fixtureDef.isSensor = circle->IsSensor;
			body->CreateFixture(&fixtureDef);
		}
	}

	void PhysicsWorld2D::DestroyBody(EntityHandle entity)
	{
		auto it = m_Impl->Bodies.find(entity);
		if (it == m_Impl->Bodies.end())
			return;

		m_Impl->World.DestroyBody(it->second);
		m_Impl->Bodies.erase(it);
	}

	bool PhysicsWorld2D::HasBody(EntityHandle entity) const
	{
		return m_Impl->Find(entity) != nullptr;
	}

	int32_t PhysicsWorld2D::Step(float seconds)
	{
		constexpr int32_t velocityIterations = 6;
		constexpr int32_t positionIterations = 2;

		if (!(seconds > 0.0f) || !std::isfinite(seconds))
			return 0;

		// Frame times like 1/20 s are not exact multiples of the step in floating point; a tiny
		// tolerance stops 3 steps' worth of time from yielding only 2 steps.
		constexpr double tolerance = 1.0e-6;
		m_Impl->Accumulator += static_cast<double>(seconds);
		int32_t steps = 0;
		while (m_Impl->Accumulator + tolerance >= FixedTimestep && steps < MaxSubsteps)
		{
			m_Impl->World.Step(FixedTimestep, velocityIterations, positionIterations);
			m_Impl->Accumulator -= FixedTimestep;
			steps++;
		}

		// After a long stall, drop the backlog instead of spiralling.
		if (m_Impl->Accumulator + tolerance >= FixedTimestep)
			m_Impl->Accumulator = std::fmod(m_Impl->Accumulator, static_cast<double>(FixedTimestep));
		if (m_Impl->Accumulator < 0.0)
			m_Impl->Accumulator = 0.0;
		return steps;
	}

	bool PhysicsWorld2D::GetTransform(EntityHandle entity, glm::vec2& position, float& angle) const
	{
		const b2Body* body = m_Impl->Find(entity);
		if (!body)
			return false;

		const b2Vec2& bodyPosition = body->GetPosition();
		position = { bodyPosition.x, bodyPosition.y };
		angle = body->GetAngle();
		return true;
	}

	void PhysicsWorld2D::SetTransform(EntityHandle entity, const glm::vec2& position, float angle)
	{
		if (b2Body* body = m_Impl->Find(entity))
		{
			body->SetTransform({ position.x, position.y }, angle);
			body->SetAwake(true);
		}
	}

	void PhysicsWorld2D::ApplyLinearImpulse(EntityHandle entity, const glm::vec2& impulse, bool wake)
	{
		if (b2Body* body = m_Impl->Find(entity))
			body->ApplyLinearImpulseToCenter({ impulse.x, impulse.y }, wake);
	}

	void PhysicsWorld2D::ApplyForce(EntityHandle entity, const glm::vec2& force, bool wake)
	{
		if (b2Body* body = m_Impl->Find(entity))
			body->ApplyForceToCenter({ force.x, force.y }, wake);
	}

	void PhysicsWorld2D::ApplyTorque(EntityHandle entity, float torque, bool wake)
	{
		if (b2Body* body = m_Impl->Find(entity))
			body->ApplyTorque(torque, wake);
	}

	void PhysicsWorld2D::ApplyAngularImpulse(EntityHandle entity, float impulse, bool wake)
	{
		if (b2Body* body = m_Impl->Find(entity))
			body->ApplyAngularImpulse(impulse, wake);
	}

	glm::vec2 PhysicsWorld2D::GetLinearVelocity(EntityHandle entity) const
	{
		const b2Body* body = m_Impl->Find(entity);
		if (!body)
			return { 0.0f, 0.0f };
		const b2Vec2& velocity = body->GetLinearVelocity();
		return { velocity.x, velocity.y };
	}

	void PhysicsWorld2D::SetLinearVelocity(EntityHandle entity, const glm::vec2& velocity)
	{
		if (b2Body* body = m_Impl->Find(entity))
		{
			body->SetLinearVelocity({ velocity.x, velocity.y });
			body->SetAwake(true);
		}
	}

	float PhysicsWorld2D::GetAngularVelocity(EntityHandle entity) const
	{
		const b2Body* body = m_Impl->Find(entity);
		return body ? body->GetAngularVelocity() : 0.0f;
	}

	void PhysicsWorld2D::SetAngularVelocity(EntityHandle entity, float velocity)
	{
		if (b2Body* body = m_Impl->Find(entity))
		{
			body->SetAngularVelocity(velocity);
			body->SetAwake(true);
		}
	}

	float PhysicsWorld2D::GetMass(EntityHandle entity) const
	{
		const b2Body* body = m_Impl->Find(entity);
		return body ? body->GetMass() : 0.0f;
	}

	void PhysicsWorld2D::SetGravityScale(EntityHandle entity, float scale)
	{
		if (b2Body* body = m_Impl->Find(entity))
		{
			body->SetGravityScale(scale);
			body->SetAwake(true);
		}
	}

	glm::vec2 PhysicsWorld2D::GetGravity() const
	{
		b2Vec2 gravity = m_Impl->World.GetGravity();
		return { gravity.x, gravity.y };
	}

	void PhysicsWorld2D::SetGravity(const glm::vec2& gravity)
	{
		m_Impl->World.SetGravity({ gravity.x, gravity.y });
	}

	RaycastHit2D PhysicsWorld2D::Raycast(const glm::vec2& from, const glm::vec2& to) const
	{
		// Box2D requires a ray of non-zero length.
		if (glm::distance(from, to) <= 1.0e-6f)
			return {};

		ClosestRaycastCallback callback;
		m_Impl->World.RayCast(&callback, { from.x, from.y }, { to.x, to.y });
		return callback.Result;
	}

	std::vector<EntityHandle> PhysicsWorld2D::QueryAABB(const glm::vec2& min, const glm::vec2& max) const
	{
		b2AABB aabb;
		aabb.lowerBound.Set(std::min(min.x, max.x), std::min(min.y, max.y));
		aabb.upperBound.Set(std::max(min.x, max.x), std::max(min.y, max.y));

		AABBQueryCallback callback;
		m_Impl->World.QueryAABB(&callback, aabb);
		return std::move(callback.Entities);
	}

	std::vector<Contact2D> PhysicsWorld2D::ConsumeContacts()
	{
		std::vector<Contact2D> contacts;
		contacts.swap(m_Impl->Listener.Contacts);
		return contacts;
	}

}
