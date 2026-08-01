/// @file WorldSpawnSoATests.cpp
/// @brief Tests for typed spawn into SoA archetypes and chunking.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/World.hpp>

namespace
{
    struct Transform { float x, y, z; };
    struct Velocity { float vx, vy, vz; };
    struct PlayerTag {};
}

TEST_CASE("Typed spawn allocates chunks", "[ECS][WorldSpawn]")
{
    NGIN::ECS::World world;
    constexpr std::size_t N = 12000;
    for (std::size_t i = 0; i < N; ++i)
    {
        Transform t{float(i), 0.0f, 0.0f};
        Velocity v{1.0f, 0.0f, 0.0f};
        auto e = world.Spawn(t, v, PlayerTag{});
        CHECK(world.IsAlive(e));
    }

    CHECK(world.Stats().Chunks >= 2U);
    CHECK(world.AliveCount() == N);
}

TEST_CASE("Batch spawn resolves and reuses one archetype", "[ECS][WorldSpawn][Batch]")
{
    NGIN::ECS::World world;
    const auto entities = world.SpawnBatch(
        4096,
        Transform {7, 8, 9},
        Velocity {1, 2, 3});

    REQUIRE(entities.Size() == 4096U);
    CHECK(world.AliveCount() == 4096U);
    CHECK(world.Stats().Archetypes == 1U);
    CHECK(world.Get<Transform>(entities[1024]).x == 7.0f);
}

TEST_CASE("World reservations preserve capacity through reuse",
          "[ECS][WorldSpawn][Reserve]")
{
    NGIN::ECS::World world;
    world.ReserveEntities(8192);
    world.ReserveArchetype<Transform, Velocity>(8192);
    const auto reservedChunks = world.Stats().Chunks;
    REQUIRE(reservedChunks > 1U);

    auto entities = world.SpawnBatch(
        8192,
        Transform {1, 2, 3},
        Velocity {4, 5, 6});
    CHECK(world.Stats().Chunks == reservedChunks);
    world.DespawnBatch(std::span<const NGIN::ECS::EntityId> {
        &entities[0], entities.Size()});
    CHECK(world.AliveCount() == 0U);
    CHECK(world.Stats().Chunks == reservedChunks);

    entities = world.SpawnBatch(
        8192,
        Transform {7, 8, 9},
        Velocity {1, 1, 1});
    CHECK(world.Stats().Chunks == reservedChunks);
    CHECK(world.Get<Transform>(entities[4096]).x == 7.0f);
}
