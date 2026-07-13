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
    // Create archetype by spawning one entity
    {
        Transform t{0.0f, 0.0f, 0.0f};
        Velocity v{1.0f, 0.0f, 0.0f};
        (void)world.Spawn(t, v, PlayerTag{});
    }
    const auto perChunk = world.DebugGetChunkRowCapacity<Transform, Velocity, PlayerTag>();
    REQUIRE(perChunk > 0U);

    const auto N = perChunk * 2 + 3; // force at least 3 chunks eventually
    for (std::size_t i = 0; i < N; ++i)
    {
        Transform t{float(i), 0.0f, 0.0f};
        Velocity v{1.0f, 0.0f, 0.0f};
        auto e = world.Spawn(t, v, PlayerTag{});
        CHECK(world.IsAlive(e));
    }

    const auto chunks = world.DebugGetChunkCount<Transform, Velocity, PlayerTag>();
    INFO("Expected at least 2 chunks");
    CHECK(chunks >= 2U);
}
