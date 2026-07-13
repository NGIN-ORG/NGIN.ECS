/// @file CommandsTests.cpp
/// @brief Deferred structural changes and packed payload coverage.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Commands.hpp>
#include <NGIN/ECS/Query.hpp>

#include <memory>

namespace
{
    struct Position
    {
        int value;
    };

    struct Velocity
    {
        int value;
    };

    struct Tag
    {
    };

    struct MoveOnly
    {
        explicit MoveOnly(int input)
            : Value(std::make_unique<int>(input))
        {
        }

        MoveOnly(MoveOnly&&) noexcept            = default;
        MoveOnly& operator=(MoveOnly&&) noexcept = default;
        MoveOnly(const MoveOnly&)                = delete;
        MoveOnly& operator=(const MoveOnly&)     = delete;

        std::unique_ptr<int> Value;
    };
}

TEST_CASE("Deferred spawn flush applies move-only components", "[ECS][Commands]")
{
    NGIN::ECS::World    world;
    NGIN::ECS::Commands commands;

    commands.Spawn(Position{1}, MoveOnly{7});
    CHECK(world.AliveCount() == 0ULL);
    CHECK(commands.Size() == 1U);

    commands.Flush(world);

    CHECK(world.AliveCount() == 1ULL);
    NGIN::UIntSize count = 0;
    NGIN::ECS::Query<NGIN::ECS::Read<Position>, NGIN::ECS::Read<MoveOnly>> query {world};
    query.ForEach([&](const NGIN::ECS::RowView& row) {
      ++count;
      CHECK(row.Read<Position>().value == 1);
      CHECK(*row.Read<MoveOnly>().Value == 7);
    });
    CHECK(count == 1U);
}

TEST_CASE("Mixed commands preserve order", "[ECS][Commands]")
{
    NGIN::ECS::World    world;
    NGIN::ECS::Commands commands;

    const auto entity = world.Spawn(Position{1});
    commands.Add<Velocity>(entity, Velocity{2});
    commands.Set<Position>(entity, Position{3});
    commands.Remove<Velocity>(entity);
    commands.Spawn(Tag{});
    commands.Flush(world);

    CHECK(world.IsAlive(entity));
    CHECK(world.Get<Position>(entity).value == 3);
    CHECK_FALSE(world.Has<Velocity>(entity));

    NGIN::UIntSize tagCount = 0;
    NGIN::ECS::Query<NGIN::ECS::Read<Tag>> query {world};
    query.ForEach([&](const NGIN::ECS::RowView&) { ++tagCount; });
    CHECK(tagCount == 1U);
}

TEST_CASE("ClearWorld resets before later commands run", "[ECS][Commands]")
{
    NGIN::ECS::World    world;
    NGIN::ECS::Commands commands;

    const auto entity = world.Spawn(Position{42});
    commands.ClearWorld();
    commands.Spawn(Tag{});
    commands.Flush(world);

    CHECK_FALSE(world.IsAlive(entity));
    CHECK(world.AliveCount() == 1ULL);

    NGIN::UIntSize tagCount = 0;
    NGIN::ECS::Query<NGIN::ECS::Read<Tag>> query {world};
    query.ForEach([&](const NGIN::ECS::RowView&) { ++tagCount; });
    CHECK(tagCount == 1U);
}
