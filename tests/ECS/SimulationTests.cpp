/// @file SimulationTests.cpp
/// @brief Simulation ownership, clock, pipeline, resource, local, and event contracts.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/Simulation.hpp>

#include <stdexcept>
#include <vector>

namespace
{
    struct Position
    {
        int Value {0};
    };

    struct Rules
    {
        int Increment {1};
    };

    struct Counter
    {
        int Value {0};
    };

    struct Ping
    {
        int Value {0};
    };
}

TEST_CASE("Simulation owns the normal world and schedule path", "[ECS][Simulation]")
{
    NGIN::ECS::Simulation simulation {
        NGIN::ECS::SimulationConfig {.FixedDeltaTime = 0.0}};
    const auto entity = simulation.Spawn(Position {2});
    (void)simulation.Schedule(NGIN::ECS::Update).Each(
        "Increment",
        [](Position& position, const NGIN::ECS::FrameInfo& frame) {
            position.Value += static_cast<int>(frame.DeltaTime);
        });

    const auto result = simulation.Step({.DeltaTime = 3.0});
    CHECK(simulation.Get<Position>(entity).Value == 5);
    CHECK(result.FrameIndex == 1U);
    CHECK(result.SimulationTick == 1U);
    CHECK(result.SchedulesRun == 3U);
}

TEST_CASE("Startup runs once and variable updates advance every frame",
          "[ECS][Simulation][Clock]")
{
    NGIN::ECS::Simulation simulation {
        NGIN::ECS::SimulationConfig {.FixedDeltaTime = 0.0}};
    int startupRuns = 0;
    int updateRuns = 0;
    (void)simulation.Schedule(NGIN::ECS::Startup).System(
        "Startup",
        [&]() { ++startupRuns; });
    (void)simulation.Schedule(NGIN::ECS::Update).System(
        "Update",
        [&](const NGIN::ECS::RunContext& context) {
            ++updateRuns;
            CHECK(context.SimulationTick ==
                  static_cast<NGIN::UInt64>(updateRuns));
        });

    (void)simulation.Step({.DeltaTime = 0.0});
    (void)simulation.Step({.DeltaTime = 0.0});
    CHECK(startupRuns == 1);
    CHECK(updateRuns == 2);
    CHECK(simulation.FrameIndex() == 2U);
    CHECK(simulation.SimulationTick() == 2U);
}

TEST_CASE("Fixed accumulation handles zero one and several substeps",
          "[ECS][Simulation][Clock]")
{
    NGIN::ECS::Simulation simulation {
        NGIN::ECS::SimulationConfig {
            .FixedDeltaTime = 0.5,
            .MaxFixedStepsPerFrame = 8}};
    std::vector<NGIN::UInt64> fixedTicks;
    (void)simulation.Schedule(NGIN::ECS::FixedUpdate).System(
        "Fixed",
        [&](const NGIN::ECS::RunContext& context,
            const NGIN::ECS::FixedStepInfo& fixed) {
            fixedTicks.push_back(context.SimulationTick);
            CHECK(fixed.DeltaTime == 0.5);
        });

    const auto none = simulation.Step({.DeltaTime = 0.25});
    CHECK(none.FixedSteps == 0U);
    CHECK(none.SimulationTick == 1U);

    const auto one = simulation.Step({.DeltaTime = 0.25});
    CHECK(one.FixedSteps == 1U);
    CHECK(one.SimulationTick == 3U);

    const auto several = simulation.Step({.DeltaTime = 1.1});
    CHECK(several.FixedSteps == 2U);
    CHECK(several.SimulationTick == 6U);
    CHECK(fixedTicks == std::vector<NGIN::UInt64> {2, 4, 5});
}

TEST_CASE("Several schedules can share one change boundary",
          "[ECS][Simulation][ChangeDetection]")
{
    NGIN::ECS::Simulation simulation {
        NGIN::ECS::SimulationConfig {.FixedDeltaTime = 0.0}};
    std::vector<NGIN::UInt64> versions;
    (void)simulation.Schedule(NGIN::ECS::Update).System(
        "Update",
        [&](const NGIN::ECS::RunContext& context) {
            versions.push_back(context.ChangeVersion);
        });
    (void)simulation.Schedule(NGIN::ECS::PostUpdate).System(
        "PostUpdate",
        [&](const NGIN::ECS::RunContext& context) {
            versions.push_back(context.ChangeVersion);
        });

    (void)simulation.Step({.DeltaTime = 0.0});
    REQUIRE(versions.size() == 2U);
    CHECK(versions[0] == versions[1]);
}

TEST_CASE("Resources conflict and local state belongs to one system",
          "[ECS][Simulation][Parameters]")
{
    NGIN::ECS::Simulation simulation {
        NGIN::ECS::SimulationConfig {.FixedDeltaTime = 0.0}};
    simulation.InsertResource(Rules {.Increment = 3});
    simulation.InsertResource(Counter {});
    auto& update = simulation.Schedule(NGIN::ECS::Update);
    const auto first = update.System(
        "First",
        [](NGIN::ECS::Resource<const Rules> rules,
           NGIN::ECS::Resource<Counter> counter,
           NGIN::ECS::Local<int> local) {
            ++*local;
            counter->Value += rules->Increment + *local;
        });
    const auto second = update.System(
        "Second",
        [](NGIN::ECS::Resource<Counter> counter,
           NGIN::ECS::Local<int> local) {
            *local += 10;
            counter->Value += *local;
        });
    update.Build();
    CHECK(update.SystemStage(first) != update.SystemStage(second));

    (void)simulation.Step({.DeltaTime = 0.0});
    (void)simulation.Step({.DeltaTime = 0.0});
    CHECK(simulation.GetResource<Counter>().Value == 39);
}

TEST_CASE("Each binds resources once and supports parallel chunk reads",
          "[ECS][Simulation][Each][Resources][ParallelChunks]")
{
    NGIN::ECS::Simulation simulation {
            NGIN::ECS::SimulationConfig {
                    .Execution           = NGIN::ECS::ExecutionMode::Parallel,
                    .ParallelWorkerCount = 4,
                    .FixedDeltaTime      = 0.0}};
    simulation.InsertResource(Rules {.Increment = 7});
    simulation.ReserveEntities(10000);
    simulation.ReserveArchetype<Position>(10000);
    const auto entities = simulation.SpawnBatch(10000, Position {1});

    auto&      update = simulation.Schedule(NGIN::ECS::Update);
    const auto apply  = update.Each(
            "Apply rules",
            [](Position& position, NGIN::ECS::Resource<const Rules> rules) {
                position.Value += rules->Increment;
            });
    update.SetIterationPolicy(
            apply,
            NGIN::ECS::IterationPolicy::ParallelChunks,
            1);
    update.Build();

    CHECK(update.SystemResourceReadCount(apply) == 1U);
    CHECK(update.SystemResourceWriteCount(apply) == 0U);
    (void) simulation.Step({.DeltaTime = 0.0});
    CHECK(simulation.Get<Position>(entities[0]).Value == 8);
    CHECK(simulation.Get<Position>(entities[5000]).Value == 8);
    CHECK(simulation.Get<Position>(entities[9999]).Value == 8);
}

TEST_CASE("Buffered and immediate events have distinct visibility",
          "[ECS][Simulation][Events]")
{
    NGIN::ECS::Simulation simulation {
        NGIN::ECS::SimulationConfig {.FixedDeltaTime = 0.0}};
    int bufferedSeen = 0;
    int immediateSeen = 0;
    (void)simulation.Schedule(NGIN::ECS::Update).System(
        "Writers",
        [](NGIN::ECS::EventWriter<Ping> buffered,
           NGIN::ECS::ImmediateEventWriter<Ping> immediate) {
            buffered.Send(Ping {1});
            immediate.Send(Ping {2});
        });
    (void)simulation.Schedule(NGIN::ECS::PostUpdate).System(
        "Reader",
        [&](NGIN::ECS::EventReader<Ping> events) {
            for (const auto& event : events)
            {
                bufferedSeen += event.Value == 1 ? 1 : 0;
                immediateSeen += event.Value == 2 ? 1 : 0;
            }
        });

    (void)simulation.Step({.DeltaTime = 0.0});
    CHECK(bufferedSeen == 0);
    CHECK(immediateSeen == 1);
    (void)simulation.Step({.DeltaTime = 0.0});
    CHECK(bufferedSeen == 1);
}

TEST_CASE("Custom schedule labels participate in configurable pipelines",
          "[ECS][Simulation][Pipeline]")
{
    NGIN::ECS::Simulation simulation {
        NGIN::ECS::SimulationConfig {.FixedDeltaTime = 0.0}};
    const auto extraction = simulation.CreateSchedule("Extraction");
    int runs = 0;
    (void)simulation.Schedule(extraction).System("Extract", [&]() { ++runs; });
    auto pipeline = simulation.Pipeline();
    pipeline.push_back({extraction, NGIN::ECS::ScheduleFrequency::Frame, false});
    simulation.SetPipeline(std::move(pipeline));

    (void)simulation.Step({.DeltaTime = 0.0});
    CHECK(runs == 1);
    CHECK(simulation.ScheduleName(extraction) == "Extraction");
}

TEST_CASE("A failed step leaves committed clocks inspectable",
          "[ECS][Simulation][Failure]")
{
    NGIN::ECS::Simulation simulation {
        NGIN::ECS::SimulationConfig {.FixedDeltaTime = 0.0}};
    (void)simulation.Schedule(NGIN::ECS::Update).System("Fail", []() {
        throw std::runtime_error("failed");
    });

    CHECK_THROWS_AS(simulation.Step({.DeltaTime = 0.0}), std::runtime_error);
    CHECK(simulation.FrameIndex() == 1U);
    CHECK(simulation.SimulationTick() == 1U);
    CHECK(simulation.GetWorld().CurrentChangeVersion() == 3U);
    CHECK(simulation.LastStepResult().SimulationTick == 1U);
    CHECK(simulation.LastStepResult().ChangeVersion == 3U);
}

TEST_CASE("Rolling diagnostics are bounded owning snapshots",
          "[ECS][Simulation][Diagnostics]")
{
    NGIN::ECS::Simulation simulation {NGIN::ECS::SimulationConfig {
        .Diagnostics = {
            .Mode = NGIN::ECS::DiagnosticsMode::Rolling,
            .HistoryLength = 2,
        },
        .FixedDeltaTime = 0.0,
    }};
    (void)simulation.Schedule(NGIN::ECS::Update).System("Measured", [] {});

    (void)simulation.Step({.DeltaTime = 0.0});
    (void)simulation.Step({.DeltaTime = 0.0});
    (void)simulation.Step({.DeltaTime = 0.0});

    REQUIRE(simulation.Profiles().Size() == 2U);
    REQUIRE(simulation.LastFrameProfile() != nullptr);
    CHECK(simulation.LastFrameProfile()->FrameIndex == 3U);
    REQUIRE_FALSE(simulation.LastFrameProfile()->Schedules.empty());
    CHECK(simulation.LastFrameProfile()->Schedules.back().Name == "PostUpdate");
    const auto& updateProfile =
        simulation.LastFrameProfile()->Schedules[0];
    REQUIRE_FALSE(updateProfile.Stages.empty());
    REQUIRE_FALSE(updateProfile.Stages[0].Systems.empty());
    CHECK(updateProfile.Stages[0].Systems[0].Name == "Measured");
    CHECK_FALSE(updateProfile.Stages[0].Systems[0].Failed);
    const auto trace = simulation.ExportChromeTrace();
    CHECK(trace.find("\"schemaVersion\":1") != std::string::npos);
    CHECK(trace.find("Measured") != std::string::npos);
}

TEST_CASE("Disabled diagnostics retain no frame history",
          "[ECS][Simulation][Diagnostics]")
{
    NGIN::ECS::Simulation simulation {
        NGIN::ECS::SimulationConfig {.FixedDeltaTime = 0.0}};
    (void)simulation.Schedule(NGIN::ECS::Update).System("Unmeasured", [] {});
    (void)simulation.Step({.DeltaTime = 0.0});
    CHECK(simulation.Profiles().Size() == 0U);
    CHECK(simulation.LastFrameProfile() == nullptr);
}

TEST_CASE("Chrome Trace export escapes names and respects its event cap",
          "[ECS][Simulation][Diagnostics][Trace]")
{
    NGIN::ECS::ProfileHistory history {1};
    NGIN::ECS::FrameProfile frame;
    frame.DurationNanoseconds = 1'000;
    NGIN::ECS::ScheduleProfile schedule;
    schedule.Name = "Update\n\"quoted\"";
    schedule.DurationNanoseconds = 500;
    frame.Schedules.push_back(std::move(schedule));
    history.Push(std::move(frame));

    const auto trace = NGIN::ECS::ChromeTraceJson(history, 2);
    CHECK(trace.find("\"traceEvents\":[") != std::string::npos);
    CHECK(trace.find("Update\\n\\\"quoted\\\"") != std::string::npos);
    CHECK(trace.find("\"cat\":\"ecs.frame\"") != std::string::npos);
    CHECK(trace.find("\"cat\":\"ecs.schedule\"") != std::string::npos);
    CHECK(trace.find("ecs.system") == std::string::npos);
}

TEST_CASE("Failed frames retain diagnostic failure state",
          "[ECS][Simulation][Diagnostics][Failure]")
{
    NGIN::ECS::Simulation simulation {NGIN::ECS::SimulationConfig {
        .Diagnostics = {
            .Mode = NGIN::ECS::DiagnosticsMode::Rolling,
            .HistoryLength = 2,
        },
        .FixedDeltaTime = 0.0,
    }};
    (void)simulation.Schedule(NGIN::ECS::Update).System("Fail", [] {
        throw std::runtime_error("profiled failure");
    });

    CHECK_THROWS_AS(simulation.Step({.DeltaTime = 0.0}), std::runtime_error);
    REQUIRE(simulation.LastFrameProfile() != nullptr);
    REQUIRE_FALSE(simulation.LastFrameProfile()->Schedules.empty());
    const auto& failedSchedule =
        simulation.LastFrameProfile()->Schedules.back();
    REQUIRE_FALSE(failedSchedule.Stages.empty());
    REQUIRE_FALSE(failedSchedule.Stages[0].Systems.empty());
    CHECK(failedSchedule.Stages[0].Systems[0].Failed);
}
