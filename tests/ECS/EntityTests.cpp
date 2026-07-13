/// @file EntityTests.cpp
/// @brief Tests for entity IDs, liveness, and immediate storage removal.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/Entity.hpp>
#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Query.hpp>

namespace
{
    struct Transform
    {
        int value;
    };

    static_assert(!std::is_copy_constructible_v<NGIN::ECS::World>);
    static_assert(!std::is_copy_assignable_v<NGIN::ECS::World>);
}

TEST_CASE("Entity IDs pack and unpack", "[ECS][Entity]")
{
    const auto id = NGIN::ECS::MakeEntityId(0x1234ABCDULL, static_cast<NGIN::UInt16>(42));
    CHECK(NGIN::ECS::GetEntityIndex(id) == 0x1234ABCDULL);
    CHECK(static_cast<NGIN::UInt16>(NGIN::ECS::GetEntityGeneration(id)) == static_cast<NGIN::UInt16>(42));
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
    CHECK(NGIN::ECS::GetEntityGeneration(e3) == static_cast<NGIN::UInt16>(2));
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
    query.ForEach([&](const NGIN::ECS::RowView& row) {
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
    CHECK(world.DebugGetChunkCount<Transform>() > 0U);

    world.Clear();

    NGIN::UIntSize count = 0;
    NGIN::ECS::Query<NGIN::ECS::Read<Transform>> query {world};
    query.ForEach([&](const NGIN::ECS::RowView&) { ++count; });

    CHECK(world.AliveCount() == 0ULL);
    CHECK(world.DebugGetChunkCount<Transform>() == 0U);
    CHECK(count == 0U);
}
