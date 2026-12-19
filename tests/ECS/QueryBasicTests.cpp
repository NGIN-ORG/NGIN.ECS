/// @file QueryBasicTests.cpp
/// @brief Query iteration, optional terms, and entity-aware access.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Query.hpp>
#include <NGIN/ECS/Commands.hpp>

#include <initializer_list>
#include <stdexcept>

namespace
{
    struct Transform
    {
        float x, y, z;
    };

    struct Velocity
    {
        float vx, vy, vz;
    };

    struct PlayerTag
    {
    };

    struct Disabled
    {
    };
}

TEST_CASE("Queries update transforms and expose entities", "[ECS][Query]")
{
    NGIN::ECS::World world;
    NGIN::Containers::Vector<NGIN::ECS::EntityId> entities;

    constexpr NGIN::UIntSize N = 128;
    for (NGIN::UIntSize i = 0; i < N; ++i)
    {
        entities.EmplaceBack(world.Spawn(Transform{float(i), 0.0f, 0.0f}, Velocity{1.0f, 2.0f, 3.0f}));
    }

    NGIN::ECS::Query<NGIN::ECS::Write<Transform>, NGIN::ECS::Read<Velocity>> query {world};
    query.ForEach([&](auto row) {
      auto&       transform = row.template Get<Transform>();
      const auto& velocity  = row.template Get<Velocity>();
      transform.x += velocity.vx * 2.0f;
      transform.y += velocity.vy * 2.0f;
      transform.z += velocity.vz * 2.0f;
      CHECK(world.IsAlive(row.Entity()));
    });

    bool ok = true;
    for (NGIN::UIntSize i = 0; i < entities.Size(); ++i)
    {
        const auto& transform = world.Get<Transform>(entities[i]);
        ok = ok &&
             transform.x == float(i) + 2.0f &&
             transform.y == 4.0f &&
             transform.z == 6.0f;
    }
    CHECK(ok);
}

TEST_CASE("Optional, With, and Without terms filter correctly", "[ECS][Query]")
{
    NGIN::ECS::World world;

    const auto withVelocity    = world.Spawn(Transform{1, 0, 0}, Velocity{1, 0, 0}, PlayerTag{});
    const auto withoutVelocity = world.Spawn(Transform{2, 0, 0}, PlayerTag{});
    (void)world.Spawn(Transform{3, 0, 0}, Velocity{1, 0, 0}, PlayerTag{}, Disabled{});

    NGIN::UIntSize matched = 0;
    NGIN::UIntSize withOptionalVelocity = 0;
    NGIN::UIntSize withoutOptionalVelocity = 0;

    NGIN::ECS::Query<
        NGIN::ECS::Read<Transform>,
        NGIN::ECS::Optional<Velocity>,
        NGIN::ECS::With<PlayerTag>,
        NGIN::ECS::Without<Disabled>
    > query {world};

    query.ForEachChunk([&](const auto& chunk) {
      for (NGIN::UIntSize rowIndex = 0; rowIndex < chunk.Count(); ++rowIndex)
      {
        ++matched;
        const auto entity = chunk.EntityAt(rowIndex);
        const auto* velocity = chunk.template TryGet<Velocity>(rowIndex);
        if (velocity)
        {
            ++withOptionalVelocity;
            CHECK(entity == withVelocity);
        }
        else
        {
            ++withoutOptionalVelocity;
            CHECK(entity == withoutVelocity);
        }
      }
    });

    CHECK(matched == 2U);
    CHECK(withOptionalVelocity == 1U);
    CHECK(withoutOptionalVelocity == 1U);
}

TEST_CASE("Write access marks changed automatically", "[ECS][Query]")
{
    NGIN::ECS::World world;
    (void)world.Spawn(Transform {1, 2, 3});
    (void)world.Spawn(Transform {4, 5, 6});
    world.AdvanceChangeVersion();

    NGIN::ECS::Query<NGIN::ECS::Write<Transform>> writeQuery {world};
    writeQuery.ForEach([](auto row) {
        row.template Get<Transform>().x += 10.0f;
    });

    NGIN::UIntSize changed = 0;
    NGIN::ECS::Query<
        NGIN::ECS::Read<Transform>,
        NGIN::ECS::Changed<Transform>> changedQuery {world};
    changedQuery.ForEach([&](auto row) {
        CHECK(row.template Get<Transform>().x >= 11.0f);
        ++changed;
    });
    CHECK(changed == 2U);
}

TEST_CASE("Active queries reject direct mutation and restore their guard",
          "[ECS][Query]")
{
    NGIN::ECS::World world;
    const auto entity = world.Spawn(Transform {1, 2, 3});
    NGIN::ECS::Query<NGIN::ECS::Read<Transform>> query {world};

    CHECK_THROWS_AS(
        query.ForEach([&](auto) {
            world.Despawn(entity);
        }),
        std::logic_error);

    CHECK(world.IsAlive(entity));
    const auto later = world.Spawn(Transform {4, 5, 6});
    CHECK(world.IsAlive(later));
}

TEST_CASE("Read-only queries may be nested", "[ECS][Query]")
{
    NGIN::ECS::World world;
    (void)world.Spawn(Transform {1, 2, 3});
    (void)world.Spawn(Transform {4, 5, 6});

    NGIN::UIntSize pairs = 0;
    NGIN::ECS::Query<NGIN::ECS::Read<Transform>> outer {world};
    outer.ForEach([&](auto) {
        NGIN::ECS::Query<NGIN::ECS::Read<Transform>> inner {world};
        inner.ForEach([&](auto) { ++pairs; });
    });
    CHECK(pairs == 4U);
}

TEST_CASE("Mutable queries cannot be nested", "[ECS][Query]")
{
    NGIN::ECS::World world;
    (void)world.Spawn(Transform {1, 2, 3});

    NGIN::ECS::Query<NGIN::ECS::Read<Transform>> outer {world};
    CHECK_THROWS_AS(
        outer.ForEach([&](auto) {
            NGIN::ECS::Query<NGIN::ECS::Write<Transform>> inner {world};
            inner.ForEach([](auto) {});
        }),
        std::logic_error);

    NGIN::ECS::Query<NGIN::ECS::Write<Transform>> later {world};
    CHECK_NOTHROW(later.ForEach([](auto row) {
        row.template Get<Transform>().x += 1.0f;
    }));
}

TEST_CASE("Every immediate mutation is guarded during iteration",
          "[ECS][Query]")
{
    NGIN::ECS::World world;
    const auto entity = world.Spawn(Transform {1, 2, 3}, Velocity {1, 2, 3});
    NGIN::ECS::Query<NGIN::ECS::Read<Transform>> query {world};

    CHECK_THROWS_AS(query.ForEach([&](auto) {
        (void)world.Spawn(Transform {});
    }), std::logic_error);
    CHECK_THROWS_AS(query.ForEach([&](auto) {
        world.Despawn(entity);
    }), std::logic_error);
    CHECK_THROWS_AS(query.ForEach([&](auto) {
        world.Add<PlayerTag>(entity, PlayerTag {});
    }), std::logic_error);
    CHECK_THROWS_AS(query.ForEach([&](auto) {
        (void)world.Remove<Velocity>(entity);
    }), std::logic_error);
    CHECK_THROWS_AS(query.ForEach([&](auto) {
        world.Clear();
    }), std::logic_error);
    CHECK_THROWS_AS(query.ForEach([&](auto) {
        world.Set<Transform>(entity, Transform {});
    }), std::logic_error);

    query.ForEach([&](auto) {
        CHECK(world.TryGetMutable<Transform>(entity) == nullptr);
        NGIN::ECS::Commands commands;
        (void)commands.Spawn(Transform {});
        CHECK(commands.Size() == 1U);
    });

    CHECK_THROWS_AS(
        query.ForEachChunk([](const auto&) {
            throw std::runtime_error("callback");
        }),
        std::runtime_error);
    CHECK_NOTHROW(world.Set<Transform>(entity, Transform {4, 5, 6}));
}

static_assert(NGIN::ECS::detail::QueryTermsValidV<
              NGIN::ECS::Read<Transform>,
              NGIN::ECS::Changed<Transform>>);
static_assert(!NGIN::ECS::detail::QueryTermsValidV<
              NGIN::ECS::Read<Transform>,
              NGIN::ECS::With<Transform>>);

TEST_CASE("Dense chunk spans share the query iteration backend", "[ECS][Query][Chunk]")
{
    NGIN::ECS::World world;
    (void)world.Spawn(Transform {1, 0, 0}, Velocity {2, 0, 0});
    (void)world.Spawn(Transform {3, 0, 0}, Velocity {4, 0, 0});
    NGIN::ECS::Query<
        NGIN::ECS::Write<Transform>,
        NGIN::ECS::Read<Velocity>> query {world};

    query.ForEachChunk([](const auto& chunk) {
        auto transforms = chunk.template WriteSpan<Transform>();
        const auto velocities = chunk.template ReadSpan<Velocity>();
        REQUIRE(transforms.size() == velocities.size());
        for (std::size_t index = 0; index < transforms.size(); ++index)
        {
            transforms[index].x += velocities[index].vx;
        }
    });

    float sum = 0.0f;
    NGIN::ECS::Query<NGIN::ECS::Read<Transform>> verify {world};
    verify.ForEach([&](auto row) { sum += row.template Get<Transform>().x; });
    CHECK(sum == 10.0f);
}

TEST_CASE("Cached query plans refresh when a new archetype appears",
          "[ECS][Query][Cache]")
{
    NGIN::ECS::World world;
    (void)world.Spawn(Transform {1, 0, 0});
    NGIN::ECS::Query<NGIN::ECS::Read<Transform>> query {world};
    NGIN::UIntSize count = 0;
    query.ForEach([&](auto) { ++count; });
    CHECK(count == 1U);

    (void)world.Spawn(Transform {2, 0, 0}, Velocity {});
    count = 0;
    query.ForEach([&](auto) { ++count; });
    CHECK(count == 2U);
}

TEST_CASE("Count and Any honor filters, versions, reservations and plan refresh",
          "[ECS][Query][Count]")
{
    using namespace NGIN::ECS;
    World world;
    Query<Write<Transform>, Without<Disabled>> active {world};
    world.ReserveArchetype<Transform>(10'000);
    CHECK_FALSE(active.Any());
    CHECK(active.Count() == 0);
    const auto entities = world.SpawnBatch(4096, Transform {});
    (void)world.Spawn(Transform {}, Disabled {});
    const auto extra = world.Spawn(Transform {}, PlayerTag {});
    world.AdvanceChangeVersion();
    Query<Changed<Transform>, Without<Disabled>> changed {world};
    Query<Added<Velocity>, Changed<Transform>> both {world};
    CHECK(active.Any());
    CHECK(active.LastRunStats().RowsVisited == 1);
    CHECK(active.Count() == 4097);
    CHECK(active.LastRunStats().RowsVisited == 4097);
    CHECK_FALSE(changed.Any());
    CHECK_FALSE(both.Any());

    world.Set(entities[4095], Transform {1, 2, 3});
    world.Set(extra, world.Get<Transform>(extra));
    world.Add(extra, Velocity {});
    CHECK(changed.Any());
    CHECK(changed.Count() == 2);
    CHECK(both.Count() == 1);
    CHECK(world.Remove<Velocity>(extra));
    CHECK_FALSE(both.Any());
    CHECK(changed.Count() == 2);
    world.Clear();
    CHECK_FALSE(active.Any());
    CHECK(changed.Count() == 0);
    (void)world.Spawn(Transform {});
    CHECK(active.Count() == 1);
}

TEST_CASE("Parallel plans skip empty and unchanged chunks and survive changes in occupancy",
          "[ECS][Query][ParallelChunks]")
{
    using namespace NGIN::ECS;
    World world;
    world.ReserveArchetype<Transform>(20000);
    const auto ids = world.SpawnBatch(7000, Transform {});
    const auto tagged = world.Spawn(Transform {}, PlayerTag {});
    world.AdvanceChangeVersion();
    world.MarkChanged<Transform>(ids[0]);
    world.MarkChanged<Transform>(ids[6999]);
    world.MarkChanged<Transform>(tagged);
    detail::WorkerPool workers {2};
    Query<Write<Transform>, Changed<Transform>> query {world};
    const auto run = [&] {
        query.ForEachParallel(workers, 1, [](auto row) {
            ++row.template Get<Transform>().x;
        });
    };
    run();
    CHECK(query.LastRunStats().RowsVisited == 3);
    CHECK(query.LastRunStats().ChunksVisited == 3);
    CHECK(world.Get<Transform>(ids[0]).x == 1);
    CHECK(world.Get<Transform>(ids[1]).x == 0);
    CHECK(world.Get<Transform>(ids[6999]).x == 1);
    CHECK(world.Get<Transform>(tagged).x == 1);
    world.Despawn(ids[0]);
    world.Despawn(tagged);
    world.Add(ids[6999], Velocity {});
    run();
    CHECK(query.LastRunStats().RowsVisited == 1);
    CHECK(world.Get<Transform>(ids[6999]).x == 2);
    world.Clear();
    run();
    CHECK(query.LastRunStats().ChunksVisited == 0);
    CHECK(query.LastRunStats().RowsVisited == 0);
}

TEST_CASE("Filtered chunks preserve order and span restrictions across dense and sparse matches",
          "[ECS][Query][Chunk]")
{
    using namespace NGIN::ECS;
    World world;
    const auto ids = world.SpawnBatch(5, Transform {});
    world.AdvanceChangeVersion();
    Query<Write<Transform>, Changed<Transform>> query {world};
    for (const auto i : {0U, 1U, 3U})
    {
        world.MarkChanged<Transform>(ids[i]);
    }
    const auto check = [&](std::initializer_list<NGIN::UIntSize> expected) {
        NGIN::UIntSize visited = 0;
        query.ForEachChunk([&](const auto& chunk) {
            REQUIRE(chunk.Count() == expected.size());
            CHECK_THROWS_AS(chunk.Entities(), std::logic_error);
            CHECK_THROWS_AS(chunk.template ReadSpan<Transform>(), std::logic_error);
            CHECK_THROWS_AS(chunk.template WriteSpan<Transform>(), std::logic_error);
            for (const auto index : expected)
            {
                CHECK(chunk.EntityAt(visited++) == ids[index]);
            }
        });
        CHECK(visited == expected.size());
        CHECK(query.LastRunStats().RowsVisited == visited);
    };
    check({0, 1, 3});
    world.MarkChanged<Transform>(ids[2]);
    world.MarkChanged<Transform>(ids[4]);
    check({0, 1, 2, 3, 4});
}
