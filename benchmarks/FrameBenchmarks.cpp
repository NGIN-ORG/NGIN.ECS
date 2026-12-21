#include <NGIN/ECS/Simulation.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace
{
    using namespace NGIN::ECS;
    using Clock = std::chrono::steady_clock;

    constexpr std::size_t Population = 100'000;
    constexpr int Frames = 12;
    constexpr int Samples = 15;

    struct Position { int X, Y, Z; };
    struct Velocity { int X, Y, Z; };
    struct Health { int Value; };
    struct Display { int X, Y, HealthValue; };
    struct Sleeping {};
    struct Spark {};

    void Require(bool valid)
    {
        if (!valid)
        {
            throw std::runtime_error("ECS benchmark state verification failed");
        }
    }

    // Populate once. Time complete steady-state runs, including stage barriers
    // and command playback, but keep validation and storage accounting outside.
    template<typename Run, typename Verify>
    void Measure(std::string_view name, World& world, int operations, Run run, Verify verify)
    {
        std::array<double, Samples> samples {};
        const auto initialBytes = world.Stats().EstimatedStorageBytes;
        run();
        auto checksum = verify(1);
        for (int sample = 0; sample < Samples; ++sample)
        {
            const auto start = Clock::now();
            run();
            const auto end = Clock::now();
            samples[static_cast<std::size_t>(sample)] =
                std::chrono::duration<double, std::micro>(end - start).count() / operations;
            checksum += verify(sample + 2);
        }
        std::sort(samples.begin(), samples.end());
        std::cout << "{\"name\":\"" << name << "\",\"median_us\":" << samples[Samples / 2]
                  << ",\"p90_us\":" << samples[(Samples - 1) * 9 / 10]
                  << ",\"initial_bytes\":" << initialBytes
                  << ",\"storage_bytes\":" << world.Stats().EstimatedStorageBytes
                  << ",\"checksum\":" << checksum << "}\n";
    }

    // The warmup populates the reserved chunks and free list. Subsequent
    // samples reuse both, with despawn and value checks outside the timer.
    void ReservedSpawn(bool batch)
    {
        World world;
        world.ReserveEntities(Population);
        world.ReserveArchetype<Position, Velocity, Sleeping>(Population);
        const auto chunks = world.Stats().Chunks;
        NGIN::Containers::Vector<EntityId> ids;
        auto run = [&] {
            if (batch)
            {
                ids = world.SpawnBatch(Population, Position {1, 2, 3}, Velocity {4, 5, 6}, Sleeping {});
            }
            else
            {
                ids.Reserve(Population);
                for (std::size_t i = 0; i < Population; ++i)
                {
                    ids.EmplaceBack(world.Spawn(Position {1, 2, 3}, Velocity {4, 5, 6}, Sleeping {}));
                }
            }
        };
        auto verify = [&](int) {
            Require(ids.Size() == Population && world.AliveCount() == Population);
            Require(world.Stats().Chunks == chunks);
            Require(Query<Added<Sleeping>> {world}.Count() == Population);
            Require(!Query<Changed<Position>> {world}.Any());
            std::uint64_t total = 0;
            for (const auto id : ids)
            {
                Require(world.Get<Position>(id).X == 1 && world.Get<Velocity>(id).Z == 6);
                total += id.PackedValue();
            }
            world.DespawnBatch({ids.data(), ids.Size()});
            ids.Clear();
            world.AdvanceChangeVersion();
            return total;
        };
        Measure(batch ? "spawn.reserved.batch" : "spawn.reserved", world, 1, run, verify);
    }

    void Migration(bool tracked)
    {
        World world;
        world.ReserveEntities(Population);
        world.ReserveArchetype<Position>(Population);
        world.ReserveArchetype<Position, Velocity>(Population);
        NGIN::Containers::Vector<EntityId> ids;
        ids.Reserve(Population);
        for (std::size_t i = 0; i < Population; ++i)
        {
            ids.EmplaceBack(world.Spawn(Position {static_cast<int>(i), 2, 3}));
        }
        Schedule observers;
        SerialExecutor serial;
        std::size_t added = 0;
        std::size_t changed = 0;
        if (tracked)
        {
            (void)observers.System("Observe", [&](Query<Added<Position>>& a, Query<Changed<Position>>& c) {
                added = a.Count();
                changed = c.Count();
            });
            (void)observers.Run(world, serial, {.ChangeVersion = world.CurrentChangeVersion()});
            Require(added == Population && changed == 0);
        }
        auto run = [&] {
            for (const auto id : ids)
            {
                world.Add(id, Velocity {1, 2, 3});
            }
            for (const auto id : ids)
            {
                Require(world.Remove<Velocity>(id));
            }
        };
        auto verify = [&](int) {
            if (tracked)
            {
                (void)observers.Run(world, serial, {.ChangeVersion = world.CurrentChangeVersion()});
                Require(added == 0 && changed == 0);
            }
            Require(world.AliveCount() == Population && !Query<With<Velocity>> {world}.Any());
            std::uint64_t total = 0;
            for (std::size_t i = 0; i < Population; ++i)
            {
                const auto& position = world.Get<Position>(ids[i]);
                Require(position.X == static_cast<int>(i) && position.Y == 2 && position.Z == 3);
                total += ids[i].PackedValue() + static_cast<std::uint64_t>(position.X);
            }
            return total;
        };
        Measure(tracked ? "migration.tracked" : "migration", world, 1, run, verify);
    }

    void Frame(std::string_view name, std::size_t toggles, ExecutionMode mode)
    {
        constexpr std::size_t sparks = 128;
        constexpr std::size_t hits = 1000;
        Simulation simulation {SimulationConfig {.Execution = mode, .ParallelWorkerCount = 8}};
        auto& world = simulation.GetWorld();
        const auto ids = world.SpawnBatch(Population, Position {}, Velocity {2, 0, 1},
                                          Health {100}, Display {0, 0, 100});
        auto& fixed = simulation.Schedule(FixedUpdate);
        const auto gravity = fixed.Each<Without<Sleeping>>("Gravity", [](Velocity& velocity) {
            --velocity.Y;
        });
        const auto integrate = fixed.Each<Without<Sleeping>>("Integrate", [](
            Position& position, const Velocity& velocity) {
            position.X += velocity.X;
            position.Y += velocity.Y;
            position.Z += velocity.Z;
        });
        int frame = 0;
        auto& update = simulation.Schedule(Update);
        (void)update.System("Gameplay", [&](Query<With<Spark>>& expired, Commands& commands) {
            ++frame;
            expired.ForEach([&](auto row) { commands.Despawn(row.Entity()); });
            for (std::size_t i = 0; i < sparks; ++i)
            {
                (void)commands.Spawn(Spark {}, Position {frame, 0, 0}, Velocity {1, 1, 1});
            }
            for (std::size_t i = 0; i < hits; ++i)
            {
                commands.Set(ids[i * (Population / hits)], Health {100 - frame % 100});
            }
            for (std::size_t i = 0; i < toggles; ++i)
            {
                if (frame % 2)
                {
                    commands.Add(ids[i], Sleeping {});
                }
                else
                {
                    commands.Remove<Sleeping>(ids[i]);
                }
            }
        });
        auto& post = simulation.Schedule(PostUpdate);
        const auto render = post.Each<Changed<Position>>("Extract", [](
            const Position& position, Display& display) {
            display.X = position.X;
            display.Y = position.Y;
        });
        std::size_t damageUpdates = 0;
        std::size_t newSparks = 0;
        (void)post.System("Health bars", [&](Query<Changed<Health>, Read<Health>, Write<Display>>& damage,
                                            Query<Added<Spark>>& spawned) {
            newSparks += spawned.Count();
            damage.ForEach([&](auto row) {
                row.template Get<Display>().HealthValue = row.template Get<Health>().Value;
                ++damageUpdates;
            });
        });
        if (mode != ExecutionMode::Serial)
        {
            fixed.SetIterationPolicy(gravity, IterationPolicy::ParallelChunks, 4096);
            fixed.SetIterationPolicy(integrate, IterationPolicy::ParallelChunks, 4096);
            post.SetIterationPolicy(render, IterationPolicy::ParallelChunks, 4096);
        }

        auto run = [&] {
            for (int step = 0; step < Frames; ++step)
            {
                (void)simulation.Step({.DeltaTime = 1.0 / 60.0});
            }
        };
        auto verify = [&](int batches) {
            Require(frame == Frames * batches && world.AliveCount() == Population + sparks);
            Require(damageUpdates == hits * static_cast<std::size_t>(frame));
            Require(newSparks == sparks * static_cast<std::size_t>(frame));
            Require(!Query<With<Sleeping>> {world}.Any());
            std::uint64_t total = 0;
            for (std::size_t i = 0; i < Population; ++i)
            {
                const auto steps = i < toggles ? frame / 2 : frame;
                const auto& position = world.Get<Position>(ids[i]);
                const auto& display = world.Get<Display>(ids[i]);
                Require(position.X == 2 * steps && position.Y == -steps * (steps + 1) / 2 &&
                        position.Z == steps);
                Require(display.X == position.X && display.Y == position.Y);
                Require(display.HealthValue == (i % (Population / hits) == 0 ? 100 - frame % 100 : 100));
                total += static_cast<std::uint64_t>(display.X - display.Y + display.HealthValue);
            }
            return total;
        };
        Measure(name, world, Frames, run, verify);
    }
}

int main()
{
    Migration(false);
    Migration(true);
    Frame("frame.typical", 256, ExecutionMode::Serial);
    Frame("frame.churn", 4096, ExecutionMode::Serial);
    Frame("frame.parallel", 256, ExecutionMode::DeterministicParallel);
    ReservedSpawn(false);
    ReservedSpawn(true);
}
