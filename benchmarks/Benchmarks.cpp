#include <NGIN/ECS/Commands.hpp>
#include <NGIN/ECS/Query.hpp>
#include <NGIN/ECS/World.hpp>
#include <NGIN/Containers/Vector.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <string_view>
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

    struct BenchmarkObservation
    {
        NGIN::UIntSize StorageBytes {0};
    };

    template<typename Fn>
    void RunBenchmark(std::string_view name, int entityCount, Fn&& function)
    {
        constexpr int iterations = 7;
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
        const auto median = samples[samples.size() / 2];
        const auto bytesPerEntity = entityCount == 0
            ? 0.0
            : static_cast<double>(observation.StorageBytes) /
              static_cast<double>(entityCount);

        std::cout << name << ": median " << median << " us, "
                  << bytesPerEntity << " storage bytes/entity\n";
        std::cout << "{\"name\":\"" << name
                  << "\",\"iterations\":" << iterations
                  << ",\"entities\":" << entityCount
                  << ",\"median_us\":" << median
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
