#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Scene/Components.h"
#include "Slapshot/Scene/Registry.h"

#include <glm/glm.hpp>

#include <vector>

namespace Slapshot {

	struct RaycastHit2D
	{
		bool Hit = false;
		EntityHandle Entity = NullEntity;
		glm::vec2 Point{ 0.0f };
		glm::vec2 Normal{ 0.0f };
		// 0 at the ray's start, 1 at its end.
		float Fraction = 1.0f;
	};

	struct Contact2D
	{
		EntityHandle EntityA = NullEntity;
		EntityHandle EntityB = NullEntity;
		// True when the two started touching, false when they stopped.
		bool Begin = true;
	};

	// The 2D physics simulation of one scene (Box2D behind a narrow interface, so nothing else in
	// the engine depends on the physics library).
	class PhysicsWorld2D
	{
	public:
		// Simulation always advances in steps of this many seconds, whatever the frame rate.
		static constexpr float FixedTimestep = 1.0f / 60.0f;
		static constexpr int32_t MaxSubsteps = 8;

		explicit PhysicsWorld2D(const glm::vec2& gravity);
		~PhysicsWorld2D();

		PhysicsWorld2D(const PhysicsWorld2D&) = delete;
		PhysicsWorld2D& operator=(const PhysicsWorld2D&) = delete;

		// Creates (or recreates) the body for an entity. Either collider may be null.
		void CreateBody(EntityHandle entity, const TransformComponent& transform, const Rigidbody2DComponent& rigidbody,
			const BoxCollider2DComponent* box, const CircleCollider2DComponent* circle);
		void DestroyBody(EntityHandle entity);
		bool HasBody(EntityHandle entity) const;

		// Advances the simulation by `seconds` of game time using fixed sub-steps; leftover time
		// carries over to the next call. Returns the number of sub-steps taken.
		int32_t Step(float seconds);

		bool GetTransform(EntityHandle entity, glm::vec2& position, float& angle) const;
		void SetTransform(EntityHandle entity, const glm::vec2& position, float angle);

		void ApplyLinearImpulse(EntityHandle entity, const glm::vec2& impulse, bool wake = true);
		void ApplyForce(EntityHandle entity, const glm::vec2& force, bool wake = true);
		void ApplyTorque(EntityHandle entity, float torque, bool wake = true);
		void ApplyAngularImpulse(EntityHandle entity, float impulse, bool wake = true);

		glm::vec2 GetLinearVelocity(EntityHandle entity) const;
		void SetLinearVelocity(EntityHandle entity, const glm::vec2& velocity);
		float GetAngularVelocity(EntityHandle entity) const;
		void SetAngularVelocity(EntityHandle entity, float velocity);
		float GetMass(EntityHandle entity) const;
		void SetGravityScale(EntityHandle entity, float scale);

		glm::vec2 GetGravity() const;
		void SetGravity(const glm::vec2& gravity);

		// The closest fixture hit by the segment from `from` to `to`.
		RaycastHit2D Raycast(const glm::vec2& from, const glm::vec2& to) const;
		// Entities with a fixture overlapping the box.
		std::vector<EntityHandle> QueryAABB(const glm::vec2& min, const glm::vec2& max) const;

		// Contacts that began or ended since the last call, in the order they happened.
		std::vector<Contact2D> ConsumeContacts();
	private:
		struct Impl;
		Scope<Impl> m_Impl;
	};

}
