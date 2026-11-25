/// @file BasicTests.cpp
/// @brief Umbrella-header and core API smoke coverage.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/ECS.hpp>

#include <type_traits>

namespace
{
    struct Position
    {
        int Value {0};
    };

    struct Velocity
    {
        int Value {0};
    };

    struct Tag {};
}

static_assert(std::is_same_v<
              decltype(std::declval<
                  const NGIN::ECS::RowView<NGIN::ECS::Read<Position>>&>()
                           .Get<Position>()),
              const Position&>);
static_assert(std::is_same_v<
              decltype(std::declval<
                  const NGIN::ECS::RowView<NGIN::ECS::Write<Position>>&>()
                           .Get<Position>()),
              Position&>);
static_assert(!NGIN::ECS::detail::QueryTermsValidV<
              NGIN::ECS::Read<Position>,
              NGIN::ECS::Write<Position>>);

TEST_CASE("Umbrella header exposes the ECS", "[ECS][Basic]")
{
    NGIN::ECS::World world;
    const auto entity = world.Spawn(Position {7});

    NGIN::ECS::Query<NGIN::ECS::Read<Position>> query {world};
    int observed = 0;
    query.ForEach([&](auto row) {
        observed = row.template Get<Position>().Value;
        CHECK(row.Entity() == entity);
    });

    CHECK(observed == 7);
}

TEST_CASE("Clearing a world discards its component transitions", "[ECS][Basic]")
{
    NGIN::ECS::World world;
    const auto first = world.Spawn(Position {7});
    world.Add<Velocity>(first, Velocity {3});
    CHECK(world.Remove<Velocity>(first));

    world.Clear();
    const auto second = world.Spawn(Position {9}, Tag {});
    world.Add<Velocity>(second, Velocity {4});
    CHECK(world.Get<Position>(second).Value == 9);
    CHECK(world.Get<Velocity>(second).Value == 4);
    CHECK(world.Has<Tag>(second));

    CHECK(world.Remove<Velocity>(second));
    CHECK(world.Get<Position>(second).Value == 9);
    CHECK(world.Has<Tag>(second));
}
