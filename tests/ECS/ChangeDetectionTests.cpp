/// @file ChangeDetectionTests.cpp
/// @brief Row-granular Added<> and Changed<> query coverage.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Query.hpp>

#include "TestAccess.hpp"

#include <limits>

namespace
{
    struct Tag
    {
    };

    struct Transform
    {
        int value;
    };
}

TEST_CASE("Added is row granular for mixed old and new rows", "[ECS][ChangeDetection]")
{
    NGIN::ECS::World world;

    for (int i = 0; i < 8; ++i)
    {
        (void)world.Spawn(Tag{});
    }

    world.AdvanceChangeVersion();
    for (int i = 0; i < 3; ++i)
    {
        (void)world.Spawn(Tag{});
    }

    NGIN::UIntSize recentAdds = 0;
    NGIN::ECS::Query<NGIN::ECS::Added<Tag>> recentQuery {world};
    recentQuery.ForEach([&](auto) { ++recentAdds; });
    CHECK(recentAdds == 3U);

    NGIN::UIntSize allAdds = 0;
    NGIN::ECS::Query<NGIN::ECS::Added<Tag>> sinceStartQuery {world, 0};
    sinceStartQuery.ForEach([&](auto) { ++allAdds; });
    CHECK(allAdds == 11U);
}

TEST_CASE("Added tracks component migration per entity", "[ECS][ChangeDetection]")
{
    NGIN::ECS::World world;

    const auto untouched = world.Spawn(Transform{1});
    const auto tagged    = world.Spawn(Transform{2});

    world.AdvanceChangeVersion();
    world.Add<Tag>(tagged, Tag{});

    NGIN::UIntSize addedCount = 0;
    bool sawTagged = false;
    bool sawUntouched = false;
    NGIN::ECS::Query<NGIN::ECS::Added<Tag>> query {world};
    query.ForEach([&](auto row) {
      ++addedCount;
      sawTagged = sawTagged || row.Entity() == tagged;
      sawUntouched = sawUntouched || row.Entity() == untouched;
    });

    CHECK(addedCount == 1U);
    CHECK(sawTagged);
    CHECK_FALSE(sawUntouched);
}

TEST_CASE("Changed is row granular and explicit", "[ECS][ChangeDetection]")
{
    NGIN::ECS::World world;
    NGIN::Containers::Vector<NGIN::ECS::EntityId> entities;

    for (int i = 0; i < 6; ++i)
    {
        entities.EmplaceBack(world.Spawn(Transform{i}));
    }

    world.AdvanceChangeVersion();
    world.GetMutable<Transform>(entities[1]).value += 10;
    world.GetMutable<Transform>(entities[4]).value += 20;

    NGIN::UIntSize changedCount = 0;
    bool sawOne = false;
    bool sawFour = false;
    NGIN::ECS::Query<NGIN::ECS::Changed<Transform>> query {world};
    query.ForEach([&](auto row) {
      ++changedCount;
      sawOne  = sawOne  || row.Entity() == entities[1];
      sawFour = sawFour || row.Entity() == entities[4];
    });

    CHECK(changedCount == 2U);
    CHECK(sawOne);
    CHECK(sawFour);

    world.AdvanceChangeVersion();
    changedCount = 0;
    NGIN::ECS::Query<NGIN::ECS::Changed<Transform>> nextFrameQuery {world};
    nextFrameQuery.ForEach([&](auto) { ++changedCount; });
    CHECK(changedCount == 0U);
}

TEST_CASE("Change filtering remains correct across tick rollover",
          "[ECS][ChangeDetection]")
{
    NGIN::ECS::World world;
    const auto entity = world.Spawn(Transform {1});
    constexpr auto maximum = (std::numeric_limits<NGIN::UInt64>::max)();

    NGIN::ECS::detail::WorldTestAccess::SetTicks(world, maximum, maximum - 1);
    world.Set<Transform>(entity, Transform {2});

    NGIN::UIntSize beforeRollover = 0;
    NGIN::ECS::Query<
        NGIN::ECS::Read<Transform>,
        NGIN::ECS::Changed<Transform>> first {world, maximum - 1};
    first.ForEach([&](auto) { ++beforeRollover; });
    CHECK(beforeRollover == 1U);

    world.AdvanceChangeVersion();
    CHECK(world.CurrentChangeVersion() == 0U);
    world.Set<Transform>(entity, Transform {3});

    NGIN::UIntSize afterRollover = 0;
    NGIN::ECS::Query<
        NGIN::ECS::Read<Transform>,
        NGIN::ECS::Changed<Transform>> second {world, maximum};
    second.ForEach([&](auto row) {
        CHECK(row.template Get<Transform>().value == 3);
        ++afterRollover;
    });
    CHECK(afterRollover == 1U);
}

TEST_CASE("Uniform ticks survive migration, mixed batches and chunk reuse",
          "[ECS][ChangeDetection][WorldSpawn]")
{
    using namespace NGIN::ECS;
    World world;
    world.ReserveArchetype<Transform, Tag>(16);
    const auto original = world.SpawnBatch(4, Transform {1});
    world.AdvanceChangeVersion();
    world.MarkChanged<Transform>(original[1]);
    world.MarkChanged<Transform>(original[2]);

    // The destination starts with two identical nonzero change stamps.
    world.Add(original[1], Tag {});
    world.Add(original[2], Tag {});
    Query<Changed<Transform>, With<Tag>> changed {world, 1};
    CHECK(changed.Count() == 2);
    const auto fresh = world.SpawnBatch(3, Transform {2}, Tag {});
    Query<Added<Transform>, With<Tag>> added {world, 1};
    CHECK(added.Count() == 3);
    CHECK(changed.Count() == 2);

    // Swap a fresh row into a changed row's hole, then migrate it back.
    REQUIRE(world.Remove<Tag>(original[1]));
    CHECK(changed.Count() == 1);
    changed.ForEach([&](auto row) { CHECK(row.Entity() == original[2]); });
    REQUIRE(world.Remove<Tag>(fresh[2]));
    CHECK(added.Count() == 2);
    CHECK(Query<Changed<Transform>> {world, 1}.Count() == 2);

    world.Despawn(original[2]);
    world.Despawn(fresh[0]);
    world.Despawn(fresh[1]);
    world.AdvanceChangeVersion();
    const auto reused = world.SpawnBatch(5, Transform {3}, Tag {});
    CHECK(changed.Count() == 0);
    CHECK(added.Count() == 5);
    Query<Write<Transform>, With<Tag>> writable {world};
    writable.ForEach([&](auto row) {
        if (row.Entity() == reused[3])
        {
            row.template Get<Transform>().value = 4;
        }
    });
    CHECK(changed.Count() == 1);
    changed.ForEach([&](auto row) { CHECK(row.Entity() == reused[3]); });
    CHECK(added.Count() == 5);
}
