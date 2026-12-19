/// @file WorldSpawnSoATests.cpp
/// @brief Tests for typed spawn into SoA archetypes and chunking.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Query.hpp>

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

TEST_CASE("Spawn layouts follow argument order across worlds and clear",
          "[ECS][WorldSpawn][Cache]")
{
    NGIN::ECS::World world;
    NGIN::ECS::World other;
    (void)other.Spawn(PlayerTag {});
    const auto first = world.Spawn(Transform {3, 0, 0}, Velocity {4, 0, 0});
    const auto second = world.Spawn(Velocity {5, 0, 0}, Transform {6, 0, 0});
    const auto foreign = other.Spawn(Velocity {7, 0, 0}, Transform {8, 0, 0});
    CHECK(world.Stats().Archetypes == 1U);
    CHECK(world.Get<Velocity>(first).vx == 4);
    CHECK(world.Get<Transform>(second).x == 6);
    CHECK(other.Get<Velocity>(foreign).vx == 7);

    world.Clear();
    const auto batch = world.SpawnBatch(3, Velocity {9, 0, 0}, Transform {10, 0, 0});
    CHECK_FALSE(world.IsAlive(first));
    CHECK_FALSE(world.IsAlive(second));
    CHECK(world.Get<Velocity>(batch[0]).vx == 9);
    CHECK(world.Get<Transform>(batch[1]).x == 10);
}

TEST_CASE("Partial holes and swapped tail chunks remain addressable",
          "[ECS][WorldSpawn][Chunk]")
{
    using namespace NGIN::ECS;
    World world;
    constexpr auto rows = kDefaultChunkBytes /
        (sizeof(EntityId) + sizeof(Transform) + 2 * sizeof(NGIN::UInt64));
    const auto ids = world.SpawnBatch(3 * rows, Transform {1, 0, 0});
    REQUIRE(world.Stats().Chunks == 3);
    world.Despawn(ids[0]);
    const auto replacement = world.Spawn(Transform {2, 0, 0});
    CHECK(world.Stats().Chunks == 3);
    CHECK_FALSE(world.IsAlive(ids[0]));
    world.Despawn(replacement);
    for (NGIN::UIntSize index = 1; index < rows; ++index)
    {
        world.Despawn(ids[index]);
    }
    REQUIRE(world.Stats().Chunks == 2);
    for (NGIN::UIntSize index = 2 * rows; index < 3 * rows; ++index)
    {
        world.Add(ids[index], Velocity {3, 0, 0});
        REQUIRE(world.Get<Transform>(ids[index]).x == 1);
    }
    CHECK(world.AliveCount() == 2 * rows);
    CHECK(world.Get<Transform>(ids[rows]).x == 1);
    CHECK(world.Get<Velocity>(ids[3 * rows - 1]).vx == 3);
}

TEST_CASE("Bulk spawning fills holes, reuses generations and initializes every column",
          "[ECS][WorldSpawn][Batch]")
{
    using namespace NGIN::ECS;
    World world;
    const auto original = world.SpawnBatch(4000, PlayerTag {}, Velocity {}, Transform {});
    const auto first = original[2];
    const auto second = original[3000];
    world.Despawn(first);
    world.Despawn(second);
    world.AdvanceChangeVersion();
    const auto ids = world.SpawnBatch(5000, Velocity {7, 8, 9}, Transform {1, 2, 3}, PlayerTag {});
    REQUIRE(ids.Size() == 5000);
    CHECK(GetEntityIndex(ids[0]) == GetEntityIndex(second));
    CHECK(GetEntityIndex(ids[1]) == GetEntityIndex(first));
    CHECK_FALSE(world.IsAlive(first));
    CHECK_FALSE(world.IsAlive(second));
    for (const auto id : ids)
    {
        REQUIRE(world.Get<Velocity>(id).vy == 8);
        REQUIRE(world.Get<Transform>(id).z == 3);
        REQUIRE(world.Has<PlayerTag>(id));
    }
    CHECK(Query<Added<PlayerTag>> {world}.Count() == ids.Size());
    CHECK(Query<Added<Transform>> {world}.Count() == ids.Size());
    CHECK_FALSE(Query<Changed<Velocity>> {world}.Any());
    CHECK(world.SpawnBatch(0, Transform {}).Size() == 0);
    world.Clear();
    const auto empty = world.SpawnBatch(10000);
    REQUIRE(empty.Size() == 10000);
    CHECK(world.IsAlive(empty[9999]));
    CHECK_FALSE(world.IsAlive(ids[0]));
}
