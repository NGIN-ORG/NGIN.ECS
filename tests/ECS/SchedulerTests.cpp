/// @file SchedulerTests.cpp
/// @brief Typed systems, deterministic planning, ordering, and failure behavior.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/Scheduler.hpp>
#include <NGIN/ECS/Query.hpp>

#include <memory>
#include <stdexcept>
#include <vector>

namespace
{
    struct A
    {
        int Value {0};
    };

    struct Tag
    {
    };

    struct CommandPayload
    {
        static inline int Alive = 0;

        CommandPayload() noexcept
        {
            ++Alive;
        }

        CommandPayload(CommandPayload&&) noexcept
        {
            ++Alive;
        }

        CommandPayload(const CommandPayload&) = delete;

        ~CommandPayload()
        {
            --Alive;
        }
    };
}

TEST_CASE("Typed parameters derive write and read stages", "[ECS][Scheduler]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Scheduler scheduler;

    (void)world.Spawn(A {1});
    std::vector<int> order;

    const auto writer = scheduler.AddSystem(
        "Writer",
        [&](NGIN::ECS::Query<NGIN::ECS::Write<A>>& query) {
            order.push_back(1);
            query.ForEach([&](auto row) {
                row.template Get<A>().Value += 5;
            });
        });

    const auto reader = scheduler.AddSystem(
        "Reader",
        [&](NGIN::ECS::Query<NGIN::ECS::Read<A>>& query) {
            order.push_back(2);
            NGIN::UIntSize seen = 0;
            query.ForEach([&](auto row) {
                ++seen;
                CHECK(row.template Get<A>().Value == 6);
            });
            CHECK(seen == 1U);
        });

    scheduler.Build();

    CHECK(scheduler.StageCount() == 2U);
    CHECK(scheduler.StageSystemId(0, 0) == writer);
    CHECK(scheduler.StageSystemId(1, 0) == reader);
    CHECK(scheduler.SystemName(writer) == "Writer");
    CHECK(scheduler.SystemWriteCount(writer) == 1U);
    CHECK(scheduler.SystemWriteAt(writer, 0) == NGIN::ECS::GetTypeId<A>());
    CHECK(scheduler.SystemReadCount(reader) == 1U);
    CHECK_FALSE(scheduler.SystemIsStructural(writer));
    CHECK_FALSE(scheduler.SystemIsExclusive(writer));

    scheduler.Run(world);
    REQUIRE(order.size() == 2U);
    CHECK(order[0] == 1);
    CHECK(order[1] == 2);
}

TEST_CASE("Commands parameters force barriers and flush", "[ECS][Scheduler]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Scheduler scheduler;

    (void)scheduler.AddSystem("Spawner", [](NGIN::ECS::Commands& commands) {
        for (int index = 0; index < 10; ++index)
        {
            (void)commands.Spawn(Tag {});
        }
    });

    (void)scheduler.AddSystem(
        "Counter",
        [](NGIN::ECS::Query<NGIN::ECS::Read<Tag>>& query) {
            NGIN::UIntSize count = 0;
            query.ForEach([&](auto) { ++count; });
            CHECK(count == 10U);
        });

    scheduler.Run(world);
    CHECK(scheduler.StageCount() == 2U);
}

TEST_CASE("Exclusive systems run in their own stage", "[ECS][Scheduler]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Scheduler scheduler;

    (void)world.Spawn(A {1});
    std::vector<int> order;

    (void)scheduler.AddSystem(
        "Reader",
        [&](NGIN::ECS::Query<NGIN::ECS::Read<A>>& query) {
            order.push_back(1);
            query.ForEach([](auto) {});
        });

    (void)scheduler.AddExclusiveSystem(
        "Exclusive",
        [&](NGIN::ECS::ExclusiveWorld worldAccess) {
            order.push_back(2);
            worldAccess->Clear();
        });

    (void)scheduler.AddSystem(
        "Counter",
        [&](NGIN::ECS::Query<NGIN::ECS::Read<A>>& query) {
            order.push_back(3);
            NGIN::UIntSize count = 0;
            query.ForEach([&](auto) { ++count; });
            CHECK(count == 0U);
        });

    scheduler.Run(world);
    CHECK(scheduler.StageCount() == 3U);
    CHECK(order == std::vector<int> {1, 2, 3});
}

TEST_CASE("Dirty plans rebuild automatically and own move-only callables",
          "[ECS][Scheduler]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Scheduler scheduler;
    int firstRuns = 0;
    int secondRuns = 0;

    auto state = std::make_unique<int>(4);
    (void)scheduler.AddSystem(
        "First",
        [state = std::move(state), &firstRuns]() {
            firstRuns += *state;
        });

    scheduler.Run(world);
    CHECK(firstRuns == 4);

    (void)scheduler.AddSystem("Second", [&secondRuns]() {
        ++secondRuns;
    });
    scheduler.Run(world);

    CHECK(firstRuns == 8);
    CHECK(secondRuns == 1);
}

TEST_CASE("Explicit ordering is deterministic and cycles are rejected",
          "[ECS][Scheduler]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Scheduler scheduler;
    std::vector<int> order;

    const auto first = scheduler.AddSystem("First", [&]() { order.push_back(1); });
    const auto second = scheduler.AddSystem("Second", [&]() { order.push_back(2); });
    scheduler.Before(second, first);

    scheduler.Run(world);
    CHECK(order == std::vector<int> {2, 1});

    NGIN::ECS::Scheduler cyclic;
    const auto a = cyclic.AddSystem("A", []() {});
    const auto b = cyclic.AddSystem("B", []() {});
    cyclic.Before(a, b);
    cyclic.Before(b, a);
    CHECK_THROWS_AS(cyclic.Build(), std::logic_error);
}

TEST_CASE("Explicit ordering can reverse an access conflict",
          "[ECS][Scheduler]")
{
    NGIN::ECS::World world;
    const auto entity = world.Spawn(A {1});
    NGIN::ECS::Scheduler scheduler;
    std::vector<int> order;

    const auto writer = scheduler.AddSystem(
        "Writer",
        [&](NGIN::ECS::Query<NGIN::ECS::Write<A>>& query) {
            order.push_back(2);
            query.ForEach([](auto row) {
                row.template Get<A>().Value = 9;
            });
        });
    const auto reader = scheduler.AddSystem(
        "Reader",
        [&](NGIN::ECS::Query<NGIN::ECS::Read<A>>& query) {
            order.push_back(1);
            query.ForEach([](auto row) {
                CHECK(row.template Get<A>().Value == 1);
            });
        });

    scheduler.Before(reader, writer);
    scheduler.Build();
    CHECK(scheduler.ExplicitOrderingCount() == 1U);
    CHECK(scheduler.ExplicitOrderingSource(0) == reader);
    CHECK(scheduler.ExplicitOrderingDestination(0) == writer);
    CHECK(scheduler.SystemStage(reader) == 0U);
    CHECK(scheduler.SystemStage(writer) == 1U);

    scheduler.Run(world);
    CHECK(order == std::vector<int> {1, 2});
    CHECK(world.Get<A>(entity).Value == 9);
}

TEST_CASE("Failed systems stop execution and retain their previous baseline",
          "[ECS][Scheduler]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Scheduler scheduler;
    bool shouldThrow = true;
    int laterRuns = 0;

    (void)scheduler.AddSystem("Failing", [&]() {
        if (shouldThrow)
        {
            throw std::runtime_error("system failed");
        }
    });
    (void)scheduler.AddSystem("Later", [&]() { ++laterRuns; });

    CHECK_THROWS_AS(scheduler.Run(world), std::runtime_error);
    CHECK(laterRuns == 0);

    shouldThrow = false;
    scheduler.Run(world);
    CHECK(laterRuns == 1);
}

TEST_CASE("Successful systems retain their tick when a later system fails",
          "[ECS][Scheduler]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Scheduler scheduler;

    const auto successful = scheduler.AddSystem("Successful", []() {});
    const auto failing = scheduler.AddSystem("Failing", []() {
        throw std::runtime_error("failed");
    });

    CHECK_THROWS_AS(scheduler.Run(world), std::runtime_error);
    CHECK(scheduler.SystemLastRunTick(successful) == world.CurrentTick());
    CHECK(scheduler.SystemLastRunTick(failing) == 0U);
}

TEST_CASE("System failure destroys pending command payloads", "[ECS][Scheduler]")
{
    CHECK(CommandPayload::Alive == 0);
    NGIN::ECS::World world;
    NGIN::ECS::Scheduler scheduler;

    (void)scheduler.AddSystem(
        "RecordThenFail",
        [](NGIN::ECS::Commands& commands) {
            (void)commands.Spawn(CommandPayload {});
            throw std::runtime_error("failed after recording");
        });

    CHECK_THROWS_AS(scheduler.Run(world), std::runtime_error);
    CHECK(CommandPayload::Alive == 0);
    CHECK(world.AliveCount() == 0U);
}
