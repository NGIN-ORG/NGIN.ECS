/// @file CommandsTests.cpp
/// @brief Deferred structural changes and packed payload coverage.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Commands.hpp>
#include <NGIN/ECS/Query.hpp>

#include <cstdint>
#include <memory>
#include <stdexcept>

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

    struct alignas(128) OverAligned
    {
        int Value {0};
    };

    struct LifetimeValue
    {
        static inline int Alive = 0;

        LifetimeValue() noexcept
        {
            ++Alive;
        }

        LifetimeValue(LifetimeValue&&) noexcept
        {
            ++Alive;
        }

        LifetimeValue(const LifetimeValue&) = delete;
        LifetimeValue& operator=(const LifetimeValue&) = delete;

        ~LifetimeValue()
        {
            --Alive;
        }
    };

    NGIN::ECS::Commands* ReentrantCommands = nullptr;
    NGIN::ECS::World* ReentrantWorld = nullptr;
    bool RecordingRejected = false;
    bool FlushRejected = false;

    struct ReentrantProbe
    {
        int Value {0};

        ReentrantProbe() = default;

        ReentrantProbe(const ReentrantProbe& other) noexcept
            : Value(other.Value)
        {
            if (!ReentrantCommands)
            {
                return;
            }

            try
            {
                (void)ReentrantCommands->Spawn(Tag {});
            }
            catch (const std::logic_error&)
            {
                RecordingRejected = true;
            }

            try
            {
                ReentrantCommands->Flush(*ReentrantWorld);
            }
            catch (const std::logic_error&)
            {
                FlushRejected = true;
            }
        }

        ReentrantProbe(ReentrantProbe&& other)
            : Value(other.Value)
        {
            throw std::runtime_error("throwing move must not be selected");
        }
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
    query.ForEach([&](auto row) {
      ++count;
      CHECK(row.template Get<Position>().value == 1);
      CHECK(*row.template Get<MoveOnly>().Value == 7);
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
    query.ForEach([&](auto) { ++tagCount; });
    CHECK(tagCount == 1U);
}

TEST_CASE("Deferred entities can be targeted by later commands", "[ECS][Commands]")
{
    NGIN::ECS::World    world;
    NGIN::ECS::Commands commands;

    const auto deferred = commands.Spawn(Position {1});
    commands.Add<Velocity>(deferred, Velocity {2});
    commands.Set<Position>(deferred, Position {3});
    commands.Flush(world);

    CHECK(world.AliveCount() == 1ULL);

    NGIN::UIntSize count = 0;
    NGIN::ECS::Query<
        NGIN::ECS::Read<Position>,
        NGIN::ECS::Read<Velocity>> query {world};
    query.ForEach([&](auto row) {
        ++count;
        CHECK(row.template Get<Position>().value == 3);
        CHECK(row.template Get<Velocity>().value == 2);
    });
    CHECK(count == 1U);

    CHECK_THROWS_AS(
        commands.Add<Tag>(deferred, Tag {}),
        std::invalid_argument);
}

TEST_CASE("Deferred entities are buffer-local and expire on reset",
          "[ECS][Commands]")
{
    NGIN::ECS::Commands first;
    NGIN::ECS::Commands second;
    const auto token = first.Spawn(Position {1});

    CHECK_THROWS_AS(
        second.Add<Tag>(token, Tag {}),
        std::invalid_argument);
    first.Clear();
    CHECK_THROWS_AS(
        first.Add<Tag>(token, Tag {}),
        std::invalid_argument);
}

TEST_CASE("Clearing and destroying buffers release payloads exactly once",
          "[ECS][Commands]")
{
    CHECK(LifetimeValue::Alive == 0);
    {
        NGIN::ECS::Commands commands;
        (void)commands.Spawn(LifetimeValue {});
        CHECK(LifetimeValue::Alive == 1);
        commands.Clear();
        CHECK(LifetimeValue::Alive == 0);

        (void)commands.Spawn(LifetimeValue {});
        CHECK(LifetimeValue::Alive == 1);
    }
    CHECK(LifetimeValue::Alive == 0);
}

TEST_CASE("Recording and flush reentrancy are rejected", "[ECS][Commands]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Commands commands;
    const ReentrantProbe probe;
    (void)commands.Spawn(probe);

    RecordingRejected = false;
    FlushRejected = false;
    ReentrantCommands = &commands;
    ReentrantWorld = &world;
    commands.Flush(world);
    ReentrantCommands = nullptr;
    ReentrantWorld = nullptr;

    CHECK(RecordingRejected);
    CHECK(FlushRejected);
    CHECK(commands.Size() == 0U);
    CHECK(world.AliveCount() == 1U);
}

TEST_CASE("Command payloads preserve over-alignment across growth", "[ECS][Commands]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Commands commands;

    for (int index = 0; index < 256; ++index)
    {
        (void)commands.Spawn(OverAligned {index});
    }
    commands.Flush(world);

    NGIN::UIntSize count = 0;
    NGIN::ECS::Query<NGIN::ECS::Read<OverAligned>> query {world};
    query.ForEach([&](auto row) {
        const auto& value = row.template Get<OverAligned>();
        CHECK(reinterpret_cast<std::uintptr_t>(&value) % alignof(OverAligned) == 0);
        ++count;
    });
    CHECK(count == 256U);
}

TEST_CASE("Throwing flush applies a completed prefix and empties the buffer",
          "[ECS][Commands]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Commands commands;
    const auto entity = world.Spawn(Position {1});

    (void)commands.Spawn(Tag {});
    commands.Set<Velocity>(entity, Velocity {4});
    (void)commands.Spawn(Tag {});

    CHECK_THROWS_AS(commands.Flush(world), std::out_of_range);
    CHECK(commands.Size() == 0U);
    CHECK(world.AliveCount() == 2U);

    (void)commands.Spawn(Tag {});
    commands.Flush(world);
    CHECK(world.AliveCount() == 3U);
}

TEST_CASE("Flush failures at every position preserve only the completed prefix",
          "[ECS][Commands]")
{
    for (int failingIndex = 0; failingIndex < 3; ++failingIndex)
    {
        NGIN::ECS::World world;
        NGIN::ECS::Commands commands;
        const auto entity = world.Spawn(Position {1});

        for (int index = 0; index < 3; ++index)
        {
            if (index == failingIndex)
            {
                commands.Set<Velocity>(entity, Velocity {4});
            }
            else
            {
                (void)commands.Spawn(Tag {});
            }
        }

        CHECK_THROWS_AS(commands.Flush(world), std::out_of_range);
        CHECK(commands.Size() == 0U);
        CHECK(world.AliveCount() ==
              static_cast<NGIN::UInt64>(1 + failingIndex));
    }
}

TEST_CASE("Add and Set infer component types for live and deferred targets",
          "[ECS][Commands]")
{
    using namespace NGIN::ECS;
    World world;
    Commands commands;
    const auto live = world.Spawn(Position {1});
    const auto pending = commands.Spawn(Position {2});
    const Velocity velocity {4};
    commands.Add(live, velocity);
    const Position position {3};
    commands.Set(live, position);
    commands.Add(pending, MoveOnly {5});
    commands.Set(pending, Position {6});
    commands.Flush(world);
    CHECK(world.Get<Velocity>(live).value == 4);
    CHECK(world.Get<Position>(live).value == 3);
    Query<Read<Position>, Read<MoveOnly>> result {world};
    REQUIRE(result.Count() == 1);
    result.ForEach([](auto row) {
        CHECK(row.template Get<Position>().value == 6);
        CHECK(*row.template Get<MoveOnly>().Value == 5);
    });
}
