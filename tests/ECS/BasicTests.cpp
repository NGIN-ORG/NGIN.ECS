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
