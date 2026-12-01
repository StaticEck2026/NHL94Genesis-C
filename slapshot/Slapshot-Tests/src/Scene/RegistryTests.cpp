#include <doctest/doctest.h>

#include "Slapshot/Scene/Registry.h"

#include <string>

using namespace Slapshot;

namespace {

	struct Position { float X = 0.0f, Y = 0.0f; };
	struct Name { std::string Value; };
	struct Flag {};

}

TEST_CASE("Entities are created, validated and destroyed")
{
	Registry registry;
	EntityHandle a = registry.Create();
	EntityHandle b = registry.Create();

	CHECK(a != b);
	CHECK(registry.IsValid(a));
	CHECK(registry.IsValid(b));
	CHECK_FALSE(registry.IsValid(NullEntity));
	CHECK(registry.GetAliveCount() == 2);
	CHECK(static_cast<int>(a) >= 0);

	registry.Destroy(a);
	CHECK_FALSE(registry.IsValid(a));
	CHECK(registry.GetAliveCount() == 1);

	// Destroying twice or destroying garbage is harmless.
	registry.Destroy(a);
	registry.Destroy(NullEntity);
	registry.Destroy(123456);
	CHECK(registry.GetAliveCount() == 1);
}

TEST_CASE("A reused slot gets a new handle so stale handles stay invalid")
{
	Registry registry;
	EntityHandle first = registry.Create();
	registry.Emplace<Position>(first, Position{ 1.0f, 2.0f });
	registry.Destroy(first);

	EntityHandle second = registry.Create();
	CHECK(Registry::GetIndex(second) == Registry::GetIndex(first));
	CHECK(second != first);
	CHECK_FALSE(registry.IsValid(first));
	CHECK_FALSE(registry.Has<Position>(first));
	CHECK_FALSE(registry.Has<Position>(second));
	CHECK(registry.TryGet<Position>(first) == nullptr);
}

TEST_CASE("Components are added, read, replaced and removed")
{
	Registry registry;
	EntityHandle entity = registry.Create();

	CHECK_FALSE(registry.Has<Position>(entity));
	CHECK(registry.TryGet<Position>(entity) == nullptr);

	registry.Emplace<Position>(entity, Position{ 3.0f, 4.0f });
	registry.Emplace<Name>(entity, Name{ "puck" });
	CHECK(registry.Has<Position>(entity));
	CHECK(registry.Get<Position>(entity).X == 3.0f);
	CHECK(registry.Get<Name>(entity).Value == "puck");

	registry.EmplaceOrReplace<Position>(entity, Position{ 9.0f, 9.0f });
	CHECK(registry.Get<Position>(entity).X == 9.0f);

	registry.Remove<Position>(entity);
	CHECK_FALSE(registry.Has<Position>(entity));
	CHECK(registry.Has<Name>(entity));
	// Removing something that is not there is harmless.
	registry.Remove<Position>(entity);
	registry.Remove<Flag>(entity);
}

TEST_CASE("Removing a component keeps the other entities' data intact")
{
	Registry registry;
	std::vector<EntityHandle> entities;
	for (int i = 0; i < 100; i++)
	{
		entities.push_back(registry.Create());
		registry.Emplace<Position>(entities.back(), Position{ static_cast<float>(i), 0.0f });
	}

	for (int i = 0; i < 100; i += 2)
		registry.Remove<Position>(entities[static_cast<size_t>(i)]);

	for (int i = 0; i < 100; i++)
	{
		if (i % 2 == 0)
			CHECK_FALSE(registry.Has<Position>(entities[static_cast<size_t>(i)]));
		else
			CHECK(registry.Get<Position>(entities[static_cast<size_t>(i)]).X == static_cast<float>(i));
	}
}

TEST_CASE("Views return entities that have all requested components")
{
	Registry registry;
	EntityHandle both = registry.Create();
	EntityHandle onlyPosition = registry.Create();
	EntityHandle onlyName = registry.Create();
	registry.Emplace<Position>(both);
	registry.Emplace<Name>(both);
	registry.Emplace<Position>(onlyPosition);
	registry.Emplace<Name>(onlyName);

	CHECK(registry.View<Position>() == std::vector<EntityHandle>{ both, onlyPosition });
	CHECK(registry.View<Position, Name>() == std::vector<EntityHandle>{ both });
	CHECK(registry.View<Flag>().empty());

	SUBCASE("a view is a snapshot: the registry can change while iterating it")
	{
		for (EntityHandle entity : registry.View<Position>())
		{
			registry.Destroy(entity);
			EntityHandle spawned = registry.Create();
			registry.Emplace<Position>(spawned);
		}
		CHECK(registry.View<Position>().size() == 2);
		CHECK_FALSE(registry.IsValid(both));
	}
}

TEST_CASE("Destroying an entity removes all of its components")
{
	Registry registry;
	EntityHandle entity = registry.Create();
	EntityHandle other = registry.Create();
	registry.Emplace<Position>(entity);
	registry.Emplace<Name>(entity, Name{ "gone" });
	registry.Emplace<Name>(other, Name{ "stays" });

	registry.Destroy(entity);
	CHECK(registry.View<Position>().empty());
	CHECK(registry.View<Name>() == std::vector<EntityHandle>{ other });
	CHECK(registry.Get<Name>(other).Value == "stays");
	CHECK(registry.GetAllEntities() == std::vector<EntityHandle>{ other });

	registry.Clear();
	CHECK(registry.GetAliveCount() == 0);
	CHECK_FALSE(registry.IsValid(other));
}

TEST_CASE("Slot versions wrap without producing negative or null handles")
{
	Registry registry;
	EntityHandle last = NullEntity;
	for (uint32_t i = 0; i < Registry::VersionMask + 10; i++)
	{
		EntityHandle entity = registry.Create();
		CHECK(entity != NullEntity);
		CHECK(static_cast<int>(entity) >= 0);
		CHECK(entity != last);
		last = entity;
		registry.Destroy(entity);
	}
}
