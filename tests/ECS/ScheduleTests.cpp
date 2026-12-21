/// @file ScheduleTests.cpp
/// @brief Typed systems, deterministic planning, executors, and failure behavior.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/Schedule.hpp>

#include "TestAccess.hpp"

#include <atomic>
#include <barrier>
#include <chrono>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{
    struct A
    {
        int Value {0};
    };

    struct B
    {
        int Value {0};
    };

    struct Tag
    {
    };

    struct CommandPayload
    {
        static inline int Alive = 0;

        CommandPayload() noexcept { ++Alive; }
        CommandPayload(CommandPayload&&) noexcept { ++Alive; }
        CommandPayload(const CommandPayload&) = delete;
        ~CommandPayload() { --Alive; }
    };

    NGIN::ECS::RunContext AdvanceContext(NGIN::ECS::World& world)
    {
        world.AdvanceChangeVersion();
        return NGIN::ECS::RunContext {
            .ChangeVersion = world.CurrentChangeVersion()};
    }
}

TEST_CASE("Typed parameters derive write and read stages", "[ECS][Schedule]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::SerialExecutor executor;
    (void)world.Spawn(A {1});
    std::vector<int> order;

    const auto writer = schedule.System(
        "Writer",
        [&](NGIN::ECS::Query<NGIN::ECS::Write<A>>& query) {
            order.push_back(1);
            query.ForEach([](auto row) { row.template Get<A>().Value += 5; });
        });
    const auto reader = schedule.System(
        "Reader",
        [&](NGIN::ECS::Query<NGIN::ECS::Read<A>>& query) {
            order.push_back(2);
            query.ForEach([](auto row) {
                CHECK(row.template Get<A>().Value == 6);
            });
        });

    schedule.Build();
    CHECK(schedule.StageCount() == 2U);
    CHECK(schedule.StageSystemId(0, 0) == writer);
    CHECK(schedule.StageSystemId(1, 0) == reader);
    CHECK(schedule.SystemWriteAt(writer, 0) == NGIN::ECS::GetTypeId<A>());
    CHECK(schedule.SystemReadAt(reader, 0) == NGIN::ECS::GetTypeId<A>());

    const auto context = AdvanceContext(world);
    const auto result = schedule.Run(world, executor, context);
    CHECK(result.SystemsCompleted == 2U);
    CHECK(order == std::vector<int> {1, 2});
}

TEST_CASE("Low-level schedule execution never advances change versions",
          "[ECS][Schedule][ChangeDetection]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule first;
    NGIN::ECS::Schedule second;
    NGIN::ECS::SerialExecutor executor;
    (void)first.System("First", []() {});
    (void)second.System("Second", []() {});

    const auto context = AdvanceContext(world);
    const auto version = world.CurrentChangeVersion();
    (void)first.Run(world, executor, context);
    (void)second.Run(world, executor, context);
    CHECK(world.CurrentChangeVersion() == version);
}

TEST_CASE("Each infers component access and entity context", "[ECS][Schedule][Each]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::SerialExecutor executor;
    const auto entity = world.Spawn(A {2}, B {3});
    NGIN::ECS::EntityId seen;

    const auto system = schedule.Each(
        "Move",
        [&](A& output, const B& input, NGIN::ECS::EntityId id) {
            output.Value += input.Value;
            seen = id;
        });
    schedule.Build();
    CHECK(schedule.SystemWriteAt(system, 0) == NGIN::ECS::GetTypeId<A>());
    CHECK(schedule.SystemReadAt(system, 0) == NGIN::ECS::GetTypeId<B>());

    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(seen == entity);
    CHECK(world.Get<A>(entity).Value == 5);
}

TEST_CASE("Each supports explicit filters and optional reads", "[ECS][Schedule][Each]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::SerialExecutor executor;
    const auto withOptional = world.Spawn(A {1}, B {4});
    const auto withoutOptional = world.Spawn(A {2});
    (void)world.Spawn(A {100}, Tag {});
    (void)schedule.Each<NGIN::ECS::Without<Tag>>(
        "Optional",
        [](A& value, NGIN::ECS::OptionalComponent<B> optional) {
            value.Value += optional ? optional->Value : 1;
        });

    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(world.Get<A>(withOptional).Value == 5);
    CHECK(world.Get<A>(withoutOptional).Value == 3);
}

TEST_CASE("Commands force barriers and deterministic flush", "[ECS][Schedule]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::SerialExecutor executor;
    (void)schedule.System("Spawner", [](NGIN::ECS::Commands& commands) {
        for (int index = 0; index < 10; ++index)
        {
            (void)commands.Spawn(Tag {});
        }
    });
    (void)schedule.System(
        "Counter",
        [](NGIN::ECS::Query<NGIN::ECS::Read<Tag>>& query) {
            NGIN::UIntSize count = 0;
            query.ForEach([&](auto) { ++count; });
            CHECK(count == 10U);
        });

    const auto result = schedule.Run(world, executor, AdvanceContext(world));
    CHECK(schedule.StageCount() == 2U);
    CHECK(result.CommandsApplied == 10U);
}

TEST_CASE("Explicit ordering is deterministic and cycles are rejected",
          "[ECS][Schedule]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::SerialExecutor executor;
    std::vector<int> order;
    const auto first = schedule.System("First", [&]() { order.push_back(1); });
    const auto second = schedule.System("Second", [&]() { order.push_back(2); });
    schedule.Before(second, first);
    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(order == std::vector<int> {2, 1});

    NGIN::ECS::Schedule cyclic;
    const auto a = cyclic.System("A", []() {});
    const auto b = cyclic.System("B", []() {});
    cyclic.Before(a, b);
    cyclic.Before(b, a);
    CHECK_THROWS_AS(cyclic.Build(), std::logic_error);
}

TEST_CASE("Failed systems preserve successful baselines", "[ECS][Schedule]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::SerialExecutor executor;
    const auto successful = schedule.System("Successful", []() {});
    const auto failing = schedule.System("Failing", []() {
        throw std::runtime_error("failed");
    });
    const auto context = AdvanceContext(world);

    CHECK_THROWS_AS(schedule.Run(world, executor, context), std::runtime_error);
    CHECK(schedule.SystemLastSuccessfulChangeVersion(successful) ==
          context.ChangeVersion);
    CHECK(schedule.SystemLastSuccessfulChangeVersion(failing) == 0U);
}

TEST_CASE("Failure destroys pending command payloads", "[ECS][Schedule]")
{
    CHECK(CommandPayload::Alive == 0);
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::SerialExecutor executor;
    (void)schedule.System("RecordThenFail", [](NGIN::ECS::Commands& commands) {
        (void)commands.Spawn(CommandPayload {});
        throw std::runtime_error("failed after recording");
    });

    CHECK_THROWS_AS(
        schedule.Run(world, executor, AdvanceContext(world)),
        std::runtime_error);
    CHECK(CommandPayload::Alive == 0);
    CHECK(world.AliveCount() == 0U);
}

TEST_CASE("Parallel executors overlap independent systems", "[ECS][Schedule][Parallel]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::ParallelExecutor executor;
    std::atomic<int> active {0};
    std::atomic<int> peak {0};
    const auto work = [&]() {
        const auto now = active.fetch_add(1) + 1;
        auto observed = peak.load();
        while (observed < now &&
               !peak.compare_exchange_weak(observed, now))
        {
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        active.fetch_sub(1);
    };
    (void)schedule.System("One", work);
    (void)schedule.System("Two", work);

    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(peak.load() == 2);
    CHECK(schedule.LastExecutionMode() == NGIN::ECS::ExecutionMode::Parallel);
}

TEST_CASE("Deterministic parallel command merge follows system order",
          "[ECS][Schedule][Parallel]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::DeterministicParallelExecutor executor;
    (void)schedule.System("First", [](NGIN::ECS::Commands& commands) {
        (void)commands.Spawn(A {1});
    });
    (void)schedule.System("Second", [](NGIN::ECS::Commands& commands) {
        (void)commands.Spawn(A {2});
    });

    (void)schedule.Run(world, executor, AdvanceContext(world));
    std::vector<int> values;
    NGIN::ECS::Query<NGIN::ECS::Read<A>> query {world};
    query.ForEach([&](auto row) { values.push_back(row.template Get<A>().Value); });
    CHECK(values == std::vector<int> {1, 2});
}

TEST_CASE("Run conditions skip without advancing successful baselines",
          "[ECS][Schedule][Condition]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::SerialExecutor executor;
    bool enabled = false;
    int runs = 0;
    const auto system = schedule.System("Conditional", [&]() { ++runs; });
    schedule.RunIf(system, [&](const NGIN::ECS::RunContext&) { return enabled; });
    const auto first = AdvanceContext(world);
    (void)schedule.Run(world, executor, first);
    CHECK(runs == 0);
    CHECK(schedule.SystemLastCondition(system) == NGIN::ECS::ConditionResult::Skipped);
    CHECK(schedule.SystemLastSuccessfulChangeVersion(system) == 0U);

    enabled = true;
    const auto second = AdvanceContext(world);
    (void)schedule.Run(world, executor, second);
    CHECK(runs == 1);
    CHECK(schedule.SystemLastSuccessfulChangeVersion(system) == second.ChangeVersion);
}

TEST_CASE("Groups order stable system handles", "[ECS][Schedule][Group]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::SerialExecutor executor;
    std::vector<int> order;
    const auto render = schedule.System("Render", [&]() { order.push_back(2); });
    const auto simulate = schedule.System("Simulate", [&]() { order.push_back(1); });
    const auto simulationGroup = schedule.CreateGroup("Simulation");
    const auto renderGroup = schedule.CreateGroup("Render");
    schedule.AddToGroup(simulate, simulationGroup);
    schedule.AddToGroup(render, renderGroup);
    schedule.BeforeGroup(simulationGroup, renderGroup);

    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(order == std::vector<int> {1, 2});
}

TEST_CASE("Compiled diagnostics expose edge reasons and stable formats",
          "[ECS][Schedule][Diagnostics]")
{
    NGIN::ECS::Schedule schedule;
    const auto writer = schedule.Each("Writer", [](A& value) { ++value.Value; });
    const auto reader = schedule.Each("Reader", [](const A&) {});
    schedule.After(reader, writer);
    schedule.Build();

    CHECK(schedule.ConstraintCount() >= 2U);
    CHECK(schedule.DiagnosticsText().find("component-conflict") != std::string::npos);
    CHECK(schedule.DiagnosticsJson().find("\"schemaVersion\":1") !=
          std::string::npos);
    CHECK(schedule.DiagnosticsDot().find("digraph Schedule") != std::string::npos);
}

TEST_CASE("Parallel failure discards stage commands and reports committed peers",
          "[ECS][Schedule][Parallel][Failure]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::ParallelExecutor executor;
    std::atomic<int> peerRuns {0};
    (void)schedule.System("EligiblePeer", [&] { ++peerRuns; });
    (void)schedule.System("CommandsThenFail", [](NGIN::ECS::Commands& commands) {
        (void)commands.Spawn(Tag {});
        throw std::runtime_error("parallel failure");
    });

    CHECK_THROWS_AS(
        schedule.Run(world, executor, AdvanceContext(world)),
        NGIN::ECS::ExecutionError);
    CHECK(world.AliveCount() == 0U);
    CHECK(peerRuns.load() == 1);
}

TEST_CASE("Parallel stage waits for every eligible peer after failure",
          "[ECS][Schedule][Parallel][Failure]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::ParallelExecutor executor {2};
    std::atomic<int> peerRuns {0};
    (void)schedule.System("Fail", [] {
        throw std::runtime_error("parallel failure");
    });
    (void)schedule.System("Peer", [&] { ++peerRuns; });

    CHECK_THROWS_AS(
        schedule.Run(world, executor, AdvanceContext(world)),
        NGIN::ECS::ExecutionError);
    CHECK(peerRuns.load() == 1);
}

TEST_CASE("Main-thread systems use the caller lane", "[ECS][Schedule][Parallel]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::ParallelExecutor executor;
    const auto caller = std::this_thread::get_id();
    std::thread::id observed;
    const auto system = schedule.MainThreadSystem(
        "MainThread",
        [&]() { observed = std::this_thread::get_id(); });

    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(observed == caller);
    CHECK(schedule.SystemRequiresMainThread(system));
}

TEST_CASE("ParallelChunks updates disjoint chunks through persistent workers",
          "[ECS][Schedule][ParallelChunks]")
{
    NGIN::ECS::World world;
    world.ReserveEntities(100000);
    world.ReserveArchetype<A>(100000);
    const auto entities = world.SpawnBatch(100000, A {1});
    NGIN::ECS::Schedule schedule;
    const auto update = schedule.Each("Update", [](A& value) {
        value.Value = value.Value * 3 + 1;
    });
    schedule.SetIterationPolicy(
        update,
        NGIN::ECS::IterationPolicy::ParallelChunks,
        1);
    NGIN::ECS::ParallelExecutor executor {4};

    (void)schedule.Run(world, executor, AdvanceContext(world));
    REQUIRE(executor.WorkerCount() == 4U);
    CHECK(schedule.SystemIterationPolicy(update) ==
          NGIN::ECS::IterationPolicy::ParallelChunks);
    CHECK(world.Get<A>(entities[0]).Value == 4);
    CHECK(world.Get<A>(entities[50000]).Value == 4);
    CHECK(world.Get<A>(entities[99999]).Value == 4);
}

TEST_CASE("Parallel executor reuses its worker threads between runs",
          "[ECS][Schedule][Parallel][Persistent]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::ParallelExecutor executor {2};
    std::barrier rendezvous {2};
    std::mutex mutex;
    std::set<std::thread::id> firstRun;
    std::set<std::thread::id> secondRun;
    std::atomic<int> run {0};
    const auto work = [&] {
        const auto thread = std::this_thread::get_id();
        rendezvous.arrive_and_wait();
        std::lock_guard lock(mutex);
        (run.load() == 0 ? firstRun : secondRun).insert(thread);
    };
    (void)schedule.System("One", work);
    (void)schedule.System("Two", work);

    (void)schedule.Run(world, executor, AdvanceContext(world));
    run.store(1);
    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(firstRun.size() == 2U);
    CHECK(secondRun == firstRun);
}

TEST_CASE("Only Each systems accept ParallelChunks",
          "[ECS][Schedule][ParallelChunks]")
{
    NGIN::ECS::Schedule schedule;
    const auto ordinary = schedule.System("Ordinary", [] {});
    CHECK_THROWS_AS(
        schedule.SetIterationPolicy(
            ordinary,
            NGIN::ECS::IterationPolicy::ParallelChunks),
        std::invalid_argument);
}

TEST_CASE("Deterministic parallel merge is stable for one thousand runs",
          "[ECS][Schedule][Parallel][Determinism]")
{
    NGIN::ECS::World world;
    NGIN::ECS::Schedule schedule;
    NGIN::ECS::DeterministicParallelExecutor executor {4};
    (void)schedule.System("First", [](NGIN::ECS::Commands& commands) {
        (void)commands.Spawn(A {1});
    });
    (void)schedule.System("Second", [](NGIN::ECS::Commands& commands) {
        (void)commands.Spawn(A {2});
    });
    for (int run = 0; run < 1000; ++run)
    {
        (void)schedule.Run(world, executor, AdvanceContext(world));
    }

    NGIN::UIntSize index = 0;
    NGIN::ECS::Query<NGIN::ECS::Read<A>> query {world};
    query.ForEach([&](auto row) {
        CHECK(row.template Get<A>().Value == (index % 2U == 0U ? 1 : 2));
        ++index;
    });
    CHECK(index == 2000U);
}

TEST_CASE("Change filters conflict with writers and observe later stages once",
          "[ECS][Schedule][ChangeDetection]")
{
    using namespace NGIN::ECS;
    auto verify = [](Executor& executor) {
        World world;
        Schedule schedule;
        const auto id = world.Spawn(A {});
        std::vector<NGIN::UIntSize> counts;
        const auto observer = schedule.System("Observe", [&](Query<Changed<A>>& changed) {
            counts.push_back(changed.Count());
        });
        const auto writer = schedule.Each("Write once", [](A& a) { ++a.Value; });
        bool enabled = true;
        schedule.RunIf(writer, [&](const RunContext&) { return enabled; });
        schedule.Build();
        REQUIRE(schedule.SystemReadCount(observer) == 1);
        CHECK(schedule.SystemReadAt(observer, 0) == GetTypeId<A>());
        CHECK(schedule.SystemStage(observer) < schedule.SystemStage(writer));
        const auto context = AdvanceContext(world);
        (void)schedule.Run(world, executor, context);
        enabled = false;
        (void)schedule.Run(world, executor, context);
        (void)schedule.Run(world, executor, AdvanceContext(world));
        CHECK(counts == std::vector<NGIN::UIntSize> {0, 1, 0});
        CHECK(world.Get<A>(id).Value == 1);
        CHECK(world.CurrentChangeVersion() == context.ChangeVersion + 1);
    };
    SerialExecutor serial;
    ParallelExecutor parallel {2};
    verify(serial);
    verify(parallel);
}

TEST_CASE("Scheduled filters preserve changes across skipped and failed runs and migration",
          "[ECS][Schedule][ChangeDetection]")
{
    using namespace NGIN::ECS;
    World world;
    Schedule schedule;
    SerialExecutor executor;
    const auto first = world.Spawn(A {});
    const auto last = world.Spawn(A {});
    world.MarkChanged<A>(last);
    bool fail = false;
    bool enabled = true;
    std::vector<EntityId> seen;
    NGIN::UIntSize added = 0;
    const auto observer = schedule.System("Observe", [&](Query<Changed<A>>& changes,
                                                          Query<Added<A>>& additions) {
        seen.clear();
        changes.ForEach([&](auto row) { seen.push_back(row.Entity()); });
        added = additions.Count();
        if (fail)
        {
            throw std::runtime_error("retry");
        }
    });
    schedule.RunIf(observer, [&](const RunContext&) { return enabled; });
    const auto context = AdvanceContext(world);
    (void)schedule.Run(world, executor, context);
    CHECK(seen == std::vector<EntityId> {last});
    CHECK(added == 2);
    world.Set(last, A {7});
    world.Add(first, Tag {});
    world.Add(last, Tag {});
    (void)world.SpawnBatch(5000, A {}, Tag {});
    enabled = false;
    (void)schedule.Run(world, executor, context);
    enabled = true;
    fail = true;
    CHECK_THROWS_AS(schedule.Run(world, executor, AdvanceContext(world)), std::runtime_error);
    fail = false;
    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(seen == std::vector<EntityId> {last});
    CHECK(added == 5000);
    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(seen.empty());
    CHECK(added == 0);
}

TEST_CASE("Scheduled query parameters refresh independently across clear and world reuse",
          "[ECS][Schedule][Cache]")
{
    using namespace NGIN::ECS;
    Schedule schedule;
    SerialExecutor executor;
    NGIN::UIntSize count = 0;
    NGIN::UIntSize recent = 0;
    (void)schedule.System("Count", [&](Query<Read<A>>& all, Query<Added<A>>& added) {
        count = all.Count();
        recent = added.Count();
    });
    std::optional<World> world;
    auto run = [&](NGIN::UIntSize total, NGIN::UIntSize additions) {
        (void)schedule.Run(*world, executor, AdvanceContext(*world));
        CHECK(count == total);
        CHECK(recent == additions);
    };
    world.emplace();
    (void)world->Spawn(A {});
    run(1, 1);
    run(1, 0);
    (void)world->Spawn(A {}, B {});
    run(2, 1);
    world->Clear();
    (void)world->Spawn(A {});
    run(1, 1);
    world.emplace();
    (void)world->Spawn(B {});
    (void)world->Spawn(A {}, B {});
    (void)world->Spawn(A {}, Tag {});
    (void)world->Spawn(Tag {});
    run(2, 2);
}

TEST_CASE("Deferred additions are visible after the recording system completes",
          "[ECS][Schedule][ChangeDetection]")
{
    using namespace NGIN::ECS;
    World world;
    Schedule schedule;
    SerialExecutor executor;
    std::vector<NGIN::UIntSize> counts;
    (void)schedule.System("Spawn", [&](Query<Added<A>>& query, Commands& commands) {
        counts.push_back(query.Count());
        if (counts.size() == 1)
        {
            (void)commands.Spawn(A {});
        }
    });
    const auto context = AdvanceContext(world);
    for (int pass = 0; pass < 3; ++pass)
    {
        (void)schedule.Run(world, executor, context);
    }
    CHECK(counts == std::vector<NGIN::UIntSize> {0, 1, 0});
}

TEST_CASE("Parallel Each filters and direct queries preserve separate change clocks",
          "[ECS][Schedule][ChangeDetection][ParallelChunks]")
{
    using namespace NGIN::ECS;
    World world;
    Schedule schedule;
    ParallelExecutor executor {2};
    const auto ids = world.SpawnBatch(10000, A {}, B {});
    const auto before = world.Stats().EstimatedStorageBytes;
    const auto observe = schedule.Each<Changed<A>>("Observe", [](B& output) { ++output.Value; });
    schedule.SetIterationPolicy(observe, IterationPolicy::ParallelChunks, 1);
    const auto context = AdvanceContext(world);
    (void)schedule.Run(world, executor, context);
    CHECK(world.Stats().EstimatedStorageBytes > before);
    world.GetMutable<A>(ids[0]).Value = 1;
    world.MarkChanged<A>(ids[9999]);
    (void)schedule.Run(world, executor, context);
    (void)schedule.Run(world, executor, context);
    CHECK(world.Get<B>(ids[0]).Value == 1);
    CHECK(world.Get<B>(ids[1]).Value == 0);
    CHECK(world.Get<B>(ids[9999]).Value == 1);
    CHECK(Query<Changed<A>> {world}.Count() == 2);
    CHECK(Query<Changed<B>> {world}.Count() == 2);
    Query<Write<A>> all {world};
    all.ForEachChunk([](const auto& chunk) { (void)chunk.template WriteSpan<A>(); });
    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(world.Get<B>(ids[0]).Value == 2);
    CHECK(world.Get<B>(ids[1]).Value == 1);
    CHECK(world.Get<B>(ids[9999]).Value == 2);
    CHECK_FALSE(Query<Changed<A>> {world}.Any());
}

TEST_CASE("Only occupied chunks allocate compact shared filter storage", "[ECS][Schedule][Storage]")
{
    using namespace NGIN::ECS;
    constexpr auto capacity = kDefaultChunkBytes / (sizeof(EntityId) + sizeof(A) + 2 * sizeof(NGIN::UInt64));
    constexpr auto columnBytes = capacity * sizeof(NGIN::UInt32);
    World world;
    Schedule schedule;
    SerialExecutor executor;
    world.ReserveArchetype<A>(capacity * 8);
    const auto reserved = world.Stats().EstimatedStorageBytes;
    NGIN::UIntSize added = 0;
    (void)schedule.System("Observe", [&](Query<Added<A>>& additions, Query<Changed<A>>& changes) {
        added = additions.Count();
        CHECK_FALSE(changes.Any());
    });
    (void)schedule.System("Same filter", [](Query<Changed<A>>& changes) {
        CHECK_FALSE(changes.Any());
    });
    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(world.Stats().EstimatedStorageBytes == reserved);
    (void)world.Spawn(A {});
    CHECK(world.Stats().EstimatedStorageBytes == reserved + 2 * columnBytes);
    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(added == 1);
    (void)world.SpawnBatch(capacity, A {});
    (void)schedule.Run(world, executor, AdvanceContext(world));
    CHECK(added == capacity);
    CHECK(world.Stats().EstimatedStorageBytes == reserved + 4 * columnBytes);
}

TEST_CASE("Stage sequences widen without losing changes or resurrecting old rows",
          "[ECS][Schedule][ChangeDetection]")
{
    using namespace NGIN::ECS;
    World world;
    SerialExecutor executor;
    Schedule schedule;
    const auto ids = world.SpawnBatch(4, A {});
    NGIN::UIntSize added = 0;
    std::set<EntityId> seen;
    (void)schedule.System("Observe", [&](Query<Added<A>>& additions, Query<Changed<A>>& changes) {
        added = additions.Count();
        seen.clear();
        changes.ForEach([&](auto row) { seen.insert(row.Entity()); });
    });
    const auto context = AdvanceContext(world);
    (void)schedule.Run(world, executor, context);
    REQUIRE(added == 4);
    world.MarkChanged<A>(ids[0]);
    (void)schedule.Run(world, executor, context);
    REQUIRE(seen == std::set<EntityId> {ids[0]});
    detail::WorldTestAccess::SetSequence(world, (std::numeric_limits<NGIN::UInt32>::max)());
    world.MarkChanged<A>(ids[1]);
    (void)schedule.Run(world, executor, context);
    CHECK(seen == std::set<EntityId> {ids[1]});
    CHECK(added == 0);

    // Low word zero must be distinct from the initial "never changed" stamp.
    world.MarkChanged<A>(ids[3]);
    world.Add(ids[0], Tag {}); // moves the last row into the hole
    world.Add(ids[3], Tag {});
    const auto fresh = world.Spawn(A {}, Tag {});
    (void)schedule.Run(world, executor, context);
    CHECK(seen == std::set<EntityId> {ids[3]});
    CHECK(added == 1);
    world.Set(fresh, A {7});
    REQUIRE(world.Remove<Tag>(fresh));
    (void)schedule.Run(world, executor, context);
    CHECK(seen == std::set<EntityId> {fresh});
    CHECK(added == 0);
    (void)schedule.Run(world, executor, context);
    CHECK(seen.empty());
    world.Clear();
    (void)world.SpawnBatch(5000, A {});
    Query<Write<A>> all {world};
    all.ForEachChunk([](const auto& chunk) { (void)chunk.template WriteSpan<A>(); });
    (void)schedule.Run(world, executor, context);
    CHECK(added == 5000);
    CHECK(seen.size() == 5000);
}

TEST_CASE("Scheduled change filters intersect prefixes and later scattered matches",
          "[ECS][Schedule][ChangeDetection]")
{
    using namespace NGIN::ECS;
    World world;
    Schedule schedule;
    SerialExecutor executor;
    const auto ids = world.SpawnBatch(6, A {}, B {});
    std::vector<EntityId> seen;
    (void)schedule.System("Observe", [&](Query<Changed<A>, Changed<B>>& both) {
        seen.clear();
        both.ForEach([&](auto row) { seen.push_back(row.Entity()); });
    });
    const auto context = AdvanceContext(world);
    (void)schedule.Run(world, executor, context);
    CHECK(seen.empty());
    for (auto index : {0U, 1U, 2U, 4U, 5U})
    {
        world.MarkChanged<A>(ids[index]);
    }
    for (auto index : {0U, 2U, 3U, 5U})
    {
        world.MarkChanged<B>(ids[index]);
    }
    (void)schedule.Run(world, executor, context);
    CHECK(seen == std::vector<EntityId> {ids[0], ids[2], ids[5]});
    (void)schedule.Run(world, executor, context);
    CHECK(seen.empty());
}
