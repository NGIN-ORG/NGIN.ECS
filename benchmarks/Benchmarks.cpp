#include <NGIN/ECS/Commands.hpp>
#include <NGIN/ECS/Query.hpp>
#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Schedule.hpp>
#include <NGIN/Containers/Vector.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    struct Transform
    {
        float x, y, z;
    };

    struct Velocity
    {
        float x, y, z;
    };

    struct Tag
    {
    };

    template<unsigned Bit>
    struct Feature {};

    template<unsigned... Bits>
    void PopulateSignature(NGIN::ECS::World& world, unsigned mask,
                           std::integer_sequence<unsigned, Bits...>)
    {
        const auto id = world.Spawn(Transform {});
        auto add = [&]<unsigned Bit>() {
            if (mask & (1U << Bit))
            {
                world.Add(id, Feature<Bit> {});
            }
        };
        (add.template operator()<Bits>(), ...);
    }

    struct ComputeValue
    {
        double Value {1.0};
    };

    struct BenchmarkObservation
    {
        NGIN::UIntSize StorageBytes {0};
    };

    template<typename Fn>
    void RunBenchmark(std::string_view name, int entityCount, Fn&& function)
    {
        constexpr int iterations = 15;
        (void)function();

        std::vector<long long> samples;
        samples.reserve(iterations);
        BenchmarkObservation observation {};
        for (int iteration = 0; iteration < iterations; ++iteration)
        {
            const auto begin = std::chrono::steady_clock::now();
            observation = function();
            const auto end = std::chrono::steady_clock::now();
            samples.push_back(
                std::chrono::duration_cast<std::chrono::microseconds>(
                    end - begin).count());
        }

        std::sort(samples.begin(), samples.end());
        const auto minimum = samples.front();
        const auto median = samples[samples.size() / 2];
        const auto p90 = samples[((samples.size() - 1U) * 9U) / 10U];
        const bool noisy = median > 0 &&
            static_cast<double>(p90 - minimum) /
                    static_cast<double>(median) > 0.15;
        const auto bytesPerEntity = entityCount == 0
            ? 0.0
            : static_cast<double>(observation.StorageBytes) /
              static_cast<double>(entityCount);

        std::cout << name << ": min/median/p90 " << minimum << "/"
                  << median << "/" << p90 << " us, "
                  << bytesPerEntity << " storage bytes/entity\n";
        std::cout << "{\"name\":\"" << name
                  << "\",\"iterations\":" << iterations
                  << ",\"entities\":" << entityCount
                  << ",\"minimum_us\":" << minimum
                  << ",\"median_us\":" << median
                  << ",\"p90_us\":" << p90
                  << ",\"noisy\":" << (noisy ? "true" : "false")
                  << ",\"storage_bytes\":" << observation.StorageBytes
                  << ",\"storage_bytes_per_entity\":" << bytesPerEntity
                  << "}\n";
    }
}

int main()
{
    using namespace NGIN::ECS;

    constexpr int entityCount = 100000;

    RunBenchmark("ngin.spawn", entityCount, [&] {
        World world;
        for (int index = 0; index < entityCount; ++index)
        {
            (void)world.Spawn(
                Transform {float(index), 0.0f, 0.0f},
                Velocity {1.0f, 2.0f, 3.0f},
                Tag {});
        }
        return BenchmarkObservation {world.Stats().EstimatedStorageBytes};
    });

    RunBenchmark("ngin.spawn.batch", entityCount, [&] {
        World world;
        (void)world.SpawnBatch(
            static_cast<NGIN::UIntSize>(entityCount),
            Transform {0.0f, 0.0f, 0.0f},
            Velocity {1.0f, 2.0f, 3.0f},
            Tag {});
        return BenchmarkObservation {world.Stats().EstimatedStorageBytes};
    });

    World queryWorld;
    for (int index = 0; index < entityCount; ++index)
    {
        (void)queryWorld.Spawn(
            Transform {float(index), 0.0f, 0.0f},
            Velocity {1.0f, 2.0f, 3.0f});
    }

    RunBenchmark("ngin.query.read", entityCount, [&] {
        double checksum = 0.0;
        Query<Read<Transform>, Read<Velocity>> query {queryWorld};
        query.ForEach([&](auto row) {
            checksum += static_cast<double>(row.template Get<Transform>().x);
            checksum += static_cast<double>(row.template Get<Velocity>().x);
        });
        if (checksum == 0.0)
        {
            std::abort();
        }
        return BenchmarkObservation {
            queryWorld.Stats().EstimatedStorageBytes
        };
    });

    RunBenchmark("ngin.query.write", entityCount, [&] {
        Query<Write<Transform>, Read<Velocity>> query {queryWorld};
        query.ForEach([&](auto row) {
            auto& transform = row.template Get<Transform>();
            const auto& velocity = row.template Get<Velocity>();
            transform.x += velocity.x;
            transform.y += velocity.y;
            transform.z += velocity.z;
        });
        return BenchmarkObservation {
            queryWorld.Stats().EstimatedStorageBytes
        };
    });

    RunBenchmark("ngin.query.chunk.write", entityCount, [&] {
        Query<Write<Transform>, Read<Velocity>> query {queryWorld};
        query.ForEachChunk([](const auto& chunk) {
            auto transforms = chunk.template WriteSpan<Transform>();
            const auto velocities = chunk.template ReadSpan<Velocity>();
            for (std::size_t index = 0; index < transforms.size(); ++index)
            {
                transforms[index].x += velocities[index].x;
                transforms[index].y += velocities[index].y;
                transforms[index].z += velocities[index].z;
            }
        });
        return BenchmarkObservation {queryWorld.Stats().EstimatedStorageBytes};
    });

    Schedule eachSchedule;
    SerialExecutor serialExecutor;
    (void)eachSchedule.Each(
        "Move",
        [](Transform& transform, const Velocity& velocity) {
            transform.x += velocity.x;
            transform.y += velocity.y;
            transform.z += velocity.z;
        });
    RunBenchmark("ngin.schedule.each", entityCount, [&] {
        queryWorld.AdvanceChangeVersion();
        (void)eachSchedule.Run(
            queryWorld,
            serialExecutor,
            RunContext {
                .ChangeVersion = queryWorld.CurrentChangeVersion()});
        return BenchmarkObservation {queryWorld.Stats().EstimatedStorageBytes};
    });

    Schedule parallelMemorySchedule;
    const auto parallelMemorySystem = parallelMemorySchedule.Each(
        "ParallelMove",
        [](Transform& transform, const Velocity& velocity) {
            transform.x += velocity.x;
            transform.y += velocity.y;
            transform.z += velocity.z;
        });
    parallelMemorySchedule.SetIterationPolicy(
        parallelMemorySystem,
        IterationPolicy::ParallelChunks,
        1);
    ParallelExecutor parallelExecutor {8};
    RunBenchmark("ngin.schedule.parallel_chunks.memory", entityCount, [&] {
        queryWorld.AdvanceChangeVersion();
        (void)parallelMemorySchedule.Run(
            queryWorld,
            parallelExecutor,
            RunContext {
                .ChangeVersion = queryWorld.CurrentChangeVersion()});
        return BenchmarkObservation {queryWorld.Stats().EstimatedStorageBytes};
    });

    {
        World sparse;
        const auto ids = sparse.SpawnBatch(entityCount, Transform {});
        sparse.AdvanceChangeVersion();
        sparse.MarkChanged<Transform>(ids[entityCount / 2]);
        Query<Changed<Transform>> changed {sparse};
        RunBenchmark("ngin.query.changed.sparse", entityCount, [&] {
            for (int pass = 0; pass < 128; ++pass)
            {
                if (changed.Count() != 1)
                {
                    std::abort();
                }
            }
            return BenchmarkObservation {sparse.Stats().EstimatedStorageBytes};
        });
    }

    {
        World fragmented;
        constexpr int signatures = 256;
        for (unsigned mask = 0; mask < signatures; ++mask)
        {
            PopulateSignature(fragmented, mask, std::make_integer_sequence<unsigned, 8> {});
        }
        Schedule bound;
        (void)bound.System("Any", [](Query<Read<Transform>>& query) {
            if (!query.Any())
            {
                std::abort();
            }
        });
        const RunContext context {.ChangeVersion = fragmented.CurrentChangeVersion()};
        RunBenchmark("ngin.schedule.query.any", signatures, [&] {
            for (int pass = 0; pass < 10000; ++pass)
            {
                (void)bound.Run(fragmented, serialExecutor, context);
            }
            return BenchmarkObservation {fragmented.Stats().EstimatedStorageBytes};
        });

        constexpr int parallelSignatures = 1024;
        for (unsigned mask = signatures; mask < parallelSignatures; ++mask)
        {
            PopulateSignature(fragmented, mask, std::make_integer_sequence<unsigned, 10> {});
        }
        Schedule parallel;
        const auto system = parallel.Each("Move", [](Transform& value) { ++value.x; });
        parallel.SetIterationPolicy(system, IterationPolicy::ParallelChunks, 1);
        int expected = 0;
        RunBenchmark("ngin.schedule.parallel_chunks.fragmented", parallelSignatures, [&] {
            for (int pass = 0; pass < 64; ++pass)
            {
                (void)parallel.Run(fragmented, parallelExecutor, context);
            }
            expected += 64;
            Query<Read<Transform>> verify {fragmented};
            verify.ForEach([&](auto row) {
                if (row.template Get<Transform>().x != static_cast<float>(expected))
                {
                    std::abort();
                }
            });
            return BenchmarkObservation {fragmented.Stats().EstimatedStorageBytes};
        });
    }

    constexpr int scaleEntityCount = 262144;
    constexpr int scaleFrames = 64;
    World scaleWorld;
    scaleWorld.ReserveEntities(scaleEntityCount);
    scaleWorld.ReserveArchetype<Transform, Velocity>(scaleEntityCount);
    (void)scaleWorld.SpawnBatch(
        scaleEntityCount,
        Transform {},
        Velocity {1, 2, 3});
    Schedule scaleSerialSchedule;
    (void)scaleSerialSchedule.Each(
        "Move",
        [](Transform& transform, const Velocity& velocity) {
            transform.x += velocity.x;
            transform.y += velocity.y;
            transform.z += velocity.z;
        });
    Schedule scaleParallelSchedule;
    const auto scaleParallelSystem = scaleParallelSchedule.Each(
        "Move",
        [](Transform& transform, const Velocity& velocity) {
            transform.x += velocity.x;
            transform.y += velocity.y;
            transform.z += velocity.z;
        });
    scaleParallelSchedule.SetIterationPolicy(
        scaleParallelSystem,
        IterationPolicy::ParallelChunks,
        1);
    RunBenchmark("ngin.schedule.serial.memory.scale", scaleEntityCount, [&] {
        for (int frame = 0; frame < scaleFrames; ++frame)
        {
            scaleWorld.AdvanceChangeVersion();
            (void)scaleSerialSchedule.Run(
                scaleWorld,
                serialExecutor,
                RunContext {.ChangeVersion = scaleWorld.CurrentChangeVersion()});
        }
        return BenchmarkObservation {scaleWorld.Stats().EstimatedStorageBytes};
    });
    RunBenchmark("ngin.schedule.parallel_chunks.memory.scale", scaleEntityCount, [&] {
        for (int frame = 0; frame < scaleFrames; ++frame)
        {
            scaleWorld.AdvanceChangeVersion();
            (void)scaleParallelSchedule.Run(
                scaleWorld,
                parallelExecutor,
                RunContext {.ChangeVersion = scaleWorld.CurrentChangeVersion()});
        }
        return BenchmarkObservation {scaleWorld.Stats().EstimatedStorageBytes};
    });

    RunBenchmark("ngin.schedule.each.diagnostics_rolling", entityCount, [&] {
        queryWorld.AdvanceChangeVersion();
        (void)eachSchedule.Run(
            queryWorld,
            serialExecutor,
            RunContext {
                .ChangeVersion = queryWorld.CurrentChangeVersion(),
                .Diagnostics = DiagnosticsMode::Rolling,
            });
        auto profile = eachSchedule.CaptureProfile();
        if (profile.Stages.empty())
        {
            std::abort();
        }
        return BenchmarkObservation {queryWorld.Stats().EstimatedStorageBytes};
    });

    RunBenchmark("ngin.schedule.each.diagnostics_trace", entityCount, [&] {
        queryWorld.AdvanceChangeVersion();
        (void)eachSchedule.Run(
            queryWorld,
            serialExecutor,
            RunContext {
                .ChangeVersion = queryWorld.CurrentChangeVersion(),
                .Diagnostics = DiagnosticsMode::Trace,
            });
        auto profile = eachSchedule.CaptureProfile();
        if (profile.Stages.empty())
        {
            std::abort();
        }
        return BenchmarkObservation {queryWorld.Stats().EstimatedStorageBytes};
    });

    World smallWorld;
    constexpr int smallFrames = 1024;
    (void)smallWorld.SpawnBatch(1024, Transform {}, Velocity {1, 2, 3});
    Schedule smallSerialSchedule;
    (void)smallSerialSchedule.Each(
        "SmallMove",
        [](Transform& transform, const Velocity& velocity) {
            transform.x += velocity.x;
        });
    Schedule smallParallelSchedule;
    const auto smallSystem = smallParallelSchedule.Each(
        "SmallMove",
        [](Transform& transform, const Velocity& velocity) {
            transform.x += velocity.x;
        });
    smallParallelSchedule.SetIterationPolicy(
        smallSystem,
        IterationPolicy::ParallelChunks,
        4096);
    RunBenchmark("ngin.schedule.serial.small", 1024, [&] {
        for (int frame = 0; frame < smallFrames; ++frame)
        {
            smallWorld.AdvanceChangeVersion();
            (void)smallSerialSchedule.Run(
                smallWorld,
                serialExecutor,
                RunContext {.ChangeVersion = smallWorld.CurrentChangeVersion()});
        }
        return BenchmarkObservation {smallWorld.Stats().EstimatedStorageBytes};
    });
    RunBenchmark("ngin.schedule.parallel_chunks.small_fallback", 1024, [&] {
        for (int frame = 0; frame < smallFrames; ++frame)
        {
            smallWorld.AdvanceChangeVersion();
            (void)smallParallelSchedule.Run(
                smallWorld,
                parallelExecutor,
                RunContext {.ChangeVersion = smallWorld.CurrentChangeVersion()});
        }
        return BenchmarkObservation {smallWorld.Stats().EstimatedStorageBytes};
    });

    World computeWorld;
    computeWorld.ReserveEntities(entityCount);
    computeWorld.ReserveArchetype<ComputeValue>(entityCount);
    (void)computeWorld.SpawnBatch(entityCount, ComputeValue {});
    const auto computeKernel = [](ComputeValue& value) {
        auto result = value.Value;
        for (int iteration = 0; iteration < 128; ++iteration)
        {
            result = result * 1.0000001192092896 + 0.0000009536743164;
            result -= std::floor(result * 0.0001) * 0.00001;
        }
        value.Value = result;
    };
    Schedule serialComputeSchedule;
    (void)serialComputeSchedule.Each("Compute", computeKernel);
    RunBenchmark("ngin.schedule.serial.compute", entityCount, [&] {
        computeWorld.AdvanceChangeVersion();
        (void)serialComputeSchedule.Run(
            computeWorld,
            serialExecutor,
            RunContext {.ChangeVersion = computeWorld.CurrentChangeVersion()});
        return BenchmarkObservation {computeWorld.Stats().EstimatedStorageBytes};
    });

    Schedule parallelComputeSchedule;
    const auto parallelComputeSystem =
        parallelComputeSchedule.Each("Compute", computeKernel);
    parallelComputeSchedule.SetIterationPolicy(
        parallelComputeSystem,
        IterationPolicy::ParallelChunks,
        1);
    RunBenchmark("ngin.schedule.parallel_chunks.compute", entityCount, [&] {
        computeWorld.AdvanceChangeVersion();
        (void)parallelComputeSchedule.Run(
            computeWorld,
            parallelExecutor,
            RunContext {.ChangeVersion = computeWorld.CurrentChangeVersion()});
        return BenchmarkObservation {computeWorld.Stats().EstimatedStorageBytes};
    });

    RunBenchmark("ngin.commands", entityCount, [&] {
        World world;
        Commands commands;
        for (int index = 0; index < entityCount; ++index)
        {
            (void)commands.Spawn(
                Transform {float(index), 0.0f, 0.0f},
                Velocity {1.0f, 2.0f, 3.0f},
                Tag {});
        }
        commands.Flush(world);
        return BenchmarkObservation {world.Stats().EstimatedStorageBytes};
    });

    RunBenchmark("ngin.migration", entityCount, [&] {
        World world;
        NGIN::Containers::Vector<EntityId> entities;
        entities.Reserve(entityCount);
        for (int index = 0; index < entityCount; ++index)
        {
            entities.EmplaceBack(world.Spawn(Transform {float(index), 0, 0}));
        }
        for (NGIN::UIntSize index = 0; index < entities.Size(); ++index)
        {
            world.Add<Velocity>(entities[index], Velocity {1, 2, 3});
        }
        return BenchmarkObservation {world.Stats().EstimatedStorageBytes};
    });

    RunBenchmark("ngin.despawn", entityCount, [&] {
        World world;
        NGIN::Containers::Vector<EntityId> entities;
        entities.Reserve(entityCount);
        for (int index = 0; index < entityCount; ++index)
        {
            entities.EmplaceBack(
                world.Spawn(Transform {float(index), 0.0f, 0.0f}, Tag {}));
        }
        for (NGIN::UIntSize index = 0; index < entities.Size(); ++index)
        {
            world.Despawn(entities[index]);
        }
        return BenchmarkObservation {world.Stats().EstimatedStorageBytes};
    });

    return 0;
}
