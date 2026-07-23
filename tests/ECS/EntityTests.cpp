/// @file EntityTests.cpp
/// @brief Tests for entity IDs, liveness, and immediate storage removal.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/Entity.hpp>
#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Query.hpp>

#include "TestAccess.hpp"

#include <functional>
#include <type_traits>

namespace
{
    struct Transform
    {
        int value;
    };

    static_assert(!std::is_copy_constructible_v<NGIN::ECS::World>);
    static_assert(!std::is_copy_assignable_v<NGIN::ECS::World>);
    static_assert(std::is_trivially_copyable_v<NGIN::ECS::EntityId>);
    static_assert(!std::is_convertible_v<NGIN::UInt64, NGIN::ECS::EntityId>);
    static_assert(!std::is_convertible_v<NGIN::ECS::EntityId, NGIN::UInt64>);
}

TEST_CASE("Entity IDs pack and unpack", "[ECS][Entity]")
{
    const auto id = NGIN::ECS::detail::MakeEntityId(0x1234ABCDULL, static_cast<NGIN::UInt32>(42));
    CHECK(NGIN::ECS::GetEntityIndex(id) == 0x1234ABCDULL);
    CHECK(NGIN::ECS::GetEntityGeneration(id) == static_cast<NGIN::UInt32>(42));
    CHECK(static_cast<bool>(id));
    CHECK_FALSE(static_cast<bool>(NGIN::ECS::NullEntityId));
    CHECK(std::hash<NGIN::ECS::EntityId> {}(id) ==
          std::hash<NGIN::UInt64> {}(id.PackedValue()));
}

TEST_CASE("Free slots and exhausted generations cannot resurrect handles",
          "[ECS][Entity]")
{
    NGIN::ECS::EntityAllocator allocator;
    const auto first = allocator.Create();
    allocator.Destroy(first);

    const auto fabricatedFree = NGIN::ECS::detail::MakeEntityId(
        NGIN::ECS::GetEntityIndex(first),
        allocator.GenerationAtIndex(NGIN::ECS::GetEntityIndex(first)));
    CHECK_FALSE(allocator.IsAlive(fabricatedFree));

    const auto live = allocator.Create();
    const auto index = NGIN::ECS::GetEntityIndex(live);
    NGIN::ECS::detail::EntityAllocatorTestAccess::ForceGeneration(
        allocator,
        index,
        (std::numeric_limits<NGIN::UInt32>::max)());
    const auto exhausted = NGIN::ECS::detail::MakeEntityId(
        index,
        (std::numeric_limits<NGIN::UInt32>::max)());
    REQUIRE(allocator.IsAlive(exhausted));

    allocator.Destroy(exhausted);
    CHECK_FALSE(allocator.IsAlive(exhausted));
    const auto next = allocator.Create();
    CHECK(NGIN::ECS::GetEntityIndex(next) != index);
}

TEST_CASE("Entity allocator creates, destroys, and recycles", "[ECS][Entity]")
{
    NGIN::ECS::World world;

    const auto e1 = world.Spawn();
    const auto e2 = world.Spawn();
    CHECK(world.IsAlive(e1));
    CHECK(world.IsAlive(e2));
    CHECK(world.AliveCount() == 2ULL);

    world.Despawn(e1);
    CHECK_FALSE(world.IsAlive(e1));
    CHECK(world.AliveCount() == 1ULL);

    const auto e3 = world.Spawn();
    CHECK(NGIN::ECS::GetEntityIndex(e3) == 0ULL);
    CHECK(NGIN::ECS::GetEntityGeneration(e3) == static_cast<NGIN::UInt32>(2));
    CHECK(world.IsAlive(e3));
    CHECK_FALSE(world.IsAlive(e1));
}

TEST_CASE("Despawn removes rows immediately", "[ECS][Entity]")
{
    NGIN::ECS::World world;

    const auto dead  = world.Spawn(Transform{1});
    const auto alive = world.Spawn(Transform{2});
    world.Despawn(dead);

    NGIN::UIntSize count = 0;
    bool sawAlive = false;
    bool sawDead  = false;
    NGIN::ECS::Query<NGIN::ECS::Read<Transform>> query {world};
    query.ForEach([&](auto row) {
      ++count;
      sawAlive = sawAlive || row.Entity() == alive;
      sawDead  = sawDead || row.Entity() == dead;
    });

    CHECK(count == 1U);
    CHECK(sawAlive);
    CHECK_FALSE(sawDead);
    CHECK(world.TryGet<Transform>(dead) == nullptr);
    CHECK(world.TryGet<Transform>(alive) != nullptr);
}

TEST_CASE("Clear removes all storage", "[ECS][Entity]")
{
    NGIN::ECS::World world;

    (void)world.Spawn(Transform{1});
    (void)world.Spawn(Transform{2});
    CHECK(world.Stats().Chunks > 0U);

    world.Clear();

    NGIN::UIntSize count = 0;
    NGIN::ECS::Query<NGIN::ECS::Read<Transform>> query {world};
    query.ForEach([&](auto) { ++count; });

    CHECK(world.AliveCount() == 0ULL);
    CHECK(world.Stats().Chunks == 0U);
    CHECK(count == 0U);
}
