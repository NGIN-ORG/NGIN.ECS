/// @file ChangeDetectionTests.cpp
/// @brief Row-granular Added<> and Changed<> query coverage.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Query.hpp>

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

    world.NextEpoch();
    for (int i = 0; i < 3; ++i)
    {
        (void)world.Spawn(Tag{});
    }

    NGIN::UIntSize recentAdds = 0;
    NGIN::ECS::Query<NGIN::ECS::Added<Tag>> recentQuery {world};
    recentQuery.ForEach([&](const NGIN::ECS::RowView&) { ++recentAdds; });
    CHECK(recentAdds == 3U);

    NGIN::UIntSize allAdds = 0;
    NGIN::ECS::Query<NGIN::ECS::Added<Tag>> sinceStartQuery {world, 0};
    sinceStartQuery.ForEach([&](const NGIN::ECS::RowView&) { ++allAdds; });
    CHECK(allAdds == 11U);
}

TEST_CASE("Added tracks component migration per entity", "[ECS][ChangeDetection]")
{
    NGIN::ECS::World world;

    const auto untouched = world.Spawn(Transform{1});
    const auto tagged    = world.Spawn(Transform{2});

    world.NextEpoch();
    world.Add<Tag>(tagged, Tag{});

    NGIN::UIntSize addedCount = 0;
    bool sawTagged = false;
    bool sawUntouched = false;
    NGIN::ECS::Query<NGIN::ECS::Added<Tag>> query {world};
    query.ForEach([&](const NGIN::ECS::RowView& row) {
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

    world.NextEpoch();
    world.GetMut<Transform>(entities[1]).value += 10;
    world.MarkChanged<Transform>(entities[1]);
    world.GetMut<Transform>(entities[4]).value += 20;
    world.MarkChanged<Transform>(entities[4]);

    NGIN::UIntSize changedCount = 0;
    bool sawOne = false;
    bool sawFour = false;
    NGIN::ECS::Query<NGIN::ECS::Changed<Transform>> query {world};
    query.ForEach([&](const NGIN::ECS::RowView& row) {
      ++changedCount;
      sawOne  = sawOne  || row.Entity() == entities[1];
      sawFour = sawFour || row.Entity() == entities[4];
    });

    CHECK(changedCount == 2U);
    CHECK(sawOne);
    CHECK(sawFour);

    world.NextEpoch();
    changedCount = 0;
    NGIN::ECS::Query<NGIN::ECS::Changed<Transform>> nextFrameQuery {world};
    nextFrameQuery.ForEach([&](const NGIN::ECS::RowView&) { ++changedCount; });
    CHECK(changedCount == 0U);
}
