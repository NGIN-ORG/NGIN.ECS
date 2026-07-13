/// @file SchedulerTests.cpp
/// @brief Typed system params, stage planning, and exclusive execution.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/Scheduler.hpp>
#include <NGIN/ECS/Query.hpp>

namespace
{
    struct A
    {
        int value;
    };

    struct Tag
    {
    };
}

TEST_CASE("Typed parameters derive write and read stages", "[ECS][Scheduler]")
{
    NGIN::ECS::World     world;
    NGIN::ECS::Scheduler scheduler;

    (void)world.Spawn(A{1});
    std::vector<int> order;

    auto writer = NGIN::ECS::MakeSystem("Writer", [&](NGIN::ECS::Query<NGIN::ECS::Write<A>>& query) {
      order.push_back(1);
      query.ForEach([&](const NGIN::ECS::RowView& row) {
        row.Write<A>().value += 5;
        row.MarkChanged<A>();
      });
    });

    auto reader = NGIN::ECS::MakeSystem("Reader", [&](NGIN::ECS::Query<NGIN::ECS::Read<A>>& query) {
      order.push_back(2);
      NGIN::UIntSize seen = 0;
      query.ForEach([&](const NGIN::ECS::RowView& row) {
        ++seen;
        CHECK(row.Read<A>().value == 6);
      });
      CHECK(seen == 1U);
    });

    scheduler.Register(writer);
    scheduler.Register(reader);
    scheduler.Build();

    CHECK(scheduler.StageCount() == 2U);
    scheduler.Run(world);
    REQUIRE(order.size() == 2U);
    CHECK(order[0] == 1);
    CHECK(order[1] == 2);
}

TEST_CASE("Commands parameters force barriers and flush", "[ECS][Scheduler]")
{
    NGIN::ECS::World     world;
    NGIN::ECS::Scheduler scheduler;

    auto spawner = NGIN::ECS::MakeSystem("Spawner", [&](NGIN::ECS::Commands& commands) {
      for (int i = 0; i < 10; ++i)
      {
          commands.Spawn(Tag{});
      }
    });

    auto counter = NGIN::ECS::MakeSystem("Counter", [&](NGIN::ECS::Query<NGIN::ECS::Read<Tag>>& query) {
      NGIN::UIntSize count = 0;
      query.ForEach([&](const NGIN::ECS::RowView&) { ++count; });
      CHECK(count == 10U);
    });

    scheduler.Register(spawner);
    scheduler.Register(counter);
    scheduler.Build();

    CHECK(scheduler.StageCount() == 2U);
    scheduler.Run(world);
}

TEST_CASE("Exclusive systems run in their own stage", "[ECS][Scheduler]")
{
    NGIN::ECS::World     world;
    NGIN::ECS::Scheduler scheduler;

    (void)world.Spawn(A{1});
    std::vector<int> order;

    auto reader = NGIN::ECS::MakeSystem("Reader", [&](NGIN::ECS::Query<NGIN::ECS::Read<A>>& query) {
      order.push_back(1);
      NGIN::UIntSize count = 0;
      query.ForEach([&](const NGIN::ECS::RowView&) { ++count; });
      CHECK(count == 1U);
    });

    auto exclusive = NGIN::ECS::MakeExclusiveSystem("Exclusive", [&](NGIN::ECS::ExclusiveWorld worldAccess) {
      order.push_back(2);
      worldAccess->Clear();
    });

    auto counter = NGIN::ECS::MakeSystem("Counter", [&](NGIN::ECS::Query<NGIN::ECS::Read<A>>& query) {
      order.push_back(3);
      NGIN::UIntSize count = 0;
      query.ForEach([&](const NGIN::ECS::RowView&) { ++count; });
      CHECK(count == 0U);
    });

    scheduler.Register(reader);
    scheduler.Register(exclusive);
    scheduler.Register(counter);
    scheduler.Build();

    CHECK(scheduler.StageCount() == 3U);
    scheduler.Run(world);
    REQUIRE(order.size() == 3U);
    CHECK(order[0] == 1);
    CHECK(order[1] == 2);
    CHECK(order[2] == 3);
}
