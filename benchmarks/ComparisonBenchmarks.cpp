#include <NGIN/ECS/ECS.hpp>

#include <entt/config/version.h>
#include <entt/entt.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
    struct Position
    {
        float X {0.0f};
        float Y {0.0f};
    };

    struct Velocity
    {
        float X {1.0f};
        float Y {1.0f};
    };

    struct Data
    {
        std::array<float, 8> Values {};
    };

    struct Health
    {
        float Current {100.0f};
        float Maximum {100.0f};
        bool  Alive {true};
    };

    struct Damage
    {
        float Value {1.0f};
    };

    struct Sprite
    {
        char Glyph {'?'};
    };

    struct Rotation
    {
        float Radians {0.0f};
    };

    struct Scale
    {
        float X {1.0f};
        float Y {1.0f};
    };

    struct Acceleration
    {
        float X {0.01f};
        float Y {0.02f};
    };

    struct Bounds
    {
        float MinX {-1.0f};
        float MinY {-1.0f};
        float MaxX {1.0f};
        float MaxY {1.0f};
    };

    struct Color
    {
        std::uint32_t Rgba {0xFFFFFFFFU};
    };

    struct Lifetime
    {
        float Remaining {10.0f};
    };

    struct FeatureA
    {
    };

    struct FeatureB
    {
    };

    struct FeatureC
    {
    };

    struct FeatureD
    {
    };

    struct Partition0
    {
    };

    struct Partition1
    {
    };

    struct Partition2
    {
    };

    struct Partition3
    {
    };

    struct Partition4
    {
    };

    struct Partition5
    {
    };

    struct Sleeping
    {
    };

    inline constexpr std::size_t kSignatureCount        = 64U;
    inline constexpr std::size_t kStableFramesPerSample = 32U;

    struct BenchmarkConfig
    {
        std::vector<std::size_t> EntityCounts {1024, 16384, 262144};
        std::size_t              WarmupRuns {1};
        std::size_t              MeasuredRuns {7};
    };

    struct BenchmarkRecord
    {
        std::string   Library;
        std::string   Scenario;
        std::size_t   Entities {0};
        std::size_t   Operations {0};
        long long     MinimumNanoseconds {0};
        long long     MedianNanoseconds {0};
        long long     P90Nanoseconds {0};
        std::uint64_t Checksum {0};
    };

    [[nodiscard]] std::size_t ParseSize(std::string_view text,
                                        std::string_view option,
                                        bool             allowZero = false)
    {
        std::size_t value = 0;
        const auto [end, error] =
                std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc {} || end != text.data() + text.size() ||
            (!allowZero && value == 0))
        {
            throw std::invalid_argument(
                    std::string(option) + " expects " +
                    (allowZero ? "a non-negative integer." : "a positive integer."));
        }
        return value;
    }

    [[nodiscard]] BenchmarkConfig ParseArguments(int argc, char** argv)
    {
        BenchmarkConfig config;
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view argument {argv[index]};
            const auto             requireValue = [&]() -> std::string_view {
                if (index + 1 >= argc)
                {
                    throw std::invalid_argument(
                            std::string(argument) + " requires a value.");
                }
                ++index;
                return argv[index];
            };

            if (argument == "--entities")
            {
                config.EntityCounts = {
                        ParseSize(requireValue(), "--entities")};
            }
            else if (argument == "--warmup")
            {
                config.WarmupRuns =
                        ParseSize(requireValue(), "--warmup", true);
            }
            else if (argument == "--iterations")
            {
                config.MeasuredRuns =
                        ParseSize(requireValue(), "--iterations");
            }
            else if (argument == "--help")
            {
                std::cout
                        << "Usage: ECSComparisonBenchmarks "
                           "[--entities N] [--warmup N] [--iterations N]\n"
                        << "Defaults: entity counts 1024, 16384, and 262144; "
                           "one warmup; seven measured runs.\n";
                std::exit(0);
            }
            else
            {
                throw std::invalid_argument(
                        "Unknown argument: " + std::string(argument));
            }
        }
        return config;
    }

    [[nodiscard]] std::size_t MovingEntityCount(std::size_t entityCount)
    {
        std::size_t count = 0;
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            if ((index % 5U) != 0U)
            {
                ++count;
            }
        }
        return count;
    }

    [[nodiscard]] std::size_t DataEntityCount(std::size_t entityCount)
    {
        std::size_t count = 0;
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            if ((index % 3U) != 0U)
            {
                ++count;
            }
        }
        return count;
    }

    [[nodiscard]] std::size_t CombatEntityCount(std::size_t entityCount)
    {
        std::size_t count = 0;
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            if ((index % 4U) != 0U)
            {
                ++count;
            }
        }
        return count;
    }

    [[nodiscard]] std::size_t MixedSystemOperationCount(
            std::size_t entityCount)
    {
        // Movement + Data + Complex + Health + Damage + Sprite + Render.
        return MovingEntityCount(entityCount) +
               (2U * DataEntityCount(entityCount)) +
               (4U * CombatEntityCount(entityCount));
    }

    struct FeatureSelection
    {
        bool A {false};
        bool B {false};
        bool C {false};
        bool D {false};
    };

    [[nodiscard]] FeatureSelection FeaturesFor(std::size_t entityIndex)
    {
        const auto signature        = entityIndex % kSignatureCount;
        const bool rareIntersection = (signature % 16U) == 0U;
        return FeatureSelection {
                .A = rareIntersection || (signature % 4U) != 0U,
                .B = rareIntersection || (signature % 4U) != 1U,
                .C = rareIntersection || (signature % 4U) != 2U,
                .D = rareIntersection || (signature % 4U) != 3U,
        };
    }

    [[nodiscard]] std::size_t RareConjunctionCount(std::size_t entityCount)
    {
        std::size_t count = 0;
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            const auto features = FeaturesFor(index);
            count += static_cast<std::size_t>(
                    features.A && features.B && features.C && features.D);
        }
        return count;
    }

    [[nodiscard]] std::size_t ActiveEntityCount(std::size_t entityCount)
    {
        return (entityCount + 19U) / 20U;
    }

    [[nodiscard]] std::size_t OverlappingSystemOperationCount(
            std::size_t entityCount)
    {
        std::size_t count = 0;
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            const auto features = FeaturesFor(index);
            count += static_cast<std::size_t>(features.A && features.B);
            count += static_cast<std::size_t>(features.A && features.C);
            count += static_cast<std::size_t>(features.A && features.D);
            count += static_cast<std::size_t>(features.B && features.C);
            count += static_cast<std::size_t>(features.B && features.D);
            count += static_cast<std::size_t>(features.C && features.D);
            count += static_cast<std::size_t>(
                    features.A && features.B && features.C);
            count += static_cast<std::size_t>(
                    features.A && features.B && features.D);
            count += static_cast<std::size_t>(
                    features.A && features.C && features.D);
            count += static_cast<std::size_t>(
                    features.B && features.C && features.D);
        }
        return count;
    }

    void PrintRecord(const BenchmarkRecord& record)
    {
        const double nanosecondsPerOperation =
                record.Operations == 0
                        ? 0.0
                        : static_cast<double>(record.MedianNanoseconds) /
                                  static_cast<double>(record.Operations);
        const bool noisy = record.MedianNanoseconds > 0 &&
                static_cast<double>(record.P90Nanoseconds -
                                    record.MinimumNanoseconds) /
                        static_cast<double>(record.MedianNanoseconds) > 0.15;

        std::cout << "{\"type\":\"benchmark\",\"library\":\""
                  << record.Library << "\",\"scenario\":\""
                  << record.Scenario << "\",\"entities\":"
                  << record.Entities << ",\"operations\":"
                  << record.Operations << ",\"minimum_ns\":"
                  << record.MinimumNanoseconds << ",\"median_ns\":"
                  << record.MedianNanoseconds << ",\"p90_ns\":"
                  << record.P90Nanoseconds << ",\"ns_per_operation\":"
                  << nanosecondsPerOperation << ",\"noisy\":"
                  << (noisy ? "true" : "false") << ",\"checksum\":"
                  << record.Checksum << "}\n";
    }

    template<typename Setup, typename Run>
    [[nodiscard]] BenchmarkRecord MeasureFresh(
            std::string_view       library,
            std::string_view       scenario,
            std::size_t            entityCount,
            std::size_t            operationCount,
            const BenchmarkConfig& config,
            Setup&&                setup,
            Run&&                  run)
    {
        std::uint64_t checksum = 0;
        for (std::size_t index = 0; index < config.WarmupRuns; ++index)
        {
            auto state = setup();
            checksum   = (checksum * 1099511628211ULL) ^ run(*state);
        }

        std::vector<long long> samples;
        samples.reserve(config.MeasuredRuns);
        for (std::size_t index = 0; index < config.MeasuredRuns; ++index)
        {
            auto       state  = setup();
            const auto begin  = std::chrono::steady_clock::now();
            const auto result = run(*state);
            const auto end    = std::chrono::steady_clock::now();
            checksum          = (checksum * 1099511628211ULL) ^ result;
            samples.push_back(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                            end - begin)
                            .count());
        }

        std::sort(samples.begin(), samples.end());
        const std::size_t p90Index = ((samples.size() - 1U) * 9U) / 10U;
        BenchmarkRecord   record {
                .Library            = std::string(library),
                .Scenario           = std::string(scenario),
                .Entities           = entityCount,
                .Operations         = operationCount,
                .MinimumNanoseconds = samples.front(),
                .MedianNanoseconds  = samples[samples.size() / 2U],
                .P90Nanoseconds     = samples[p90Index],
                .Checksum           = checksum,
        };
        PrintRecord(record);
        return record;
    }

    template<typename Setup, typename Run>
    [[nodiscard]] BenchmarkRecord MeasureStable(
            std::string_view       library,
            std::string_view       scenario,
            std::size_t            entityCount,
            std::size_t            operationCount,
            const BenchmarkConfig& config,
            Setup&&                setup,
            Run&&                  run)
    {
        auto          state    = setup();
        std::uint64_t checksum = 0;
        for (std::size_t index = 0; index < config.WarmupRuns; ++index)
        {
            checksum = (checksum * 1099511628211ULL) ^ run(*state);
        }

        std::vector<long long> samples;
        samples.reserve(config.MeasuredRuns);
        for (std::size_t index = 0; index < config.MeasuredRuns; ++index)
        {
            const auto begin  = std::chrono::steady_clock::now();
            const auto result = run(*state);
            const auto end    = std::chrono::steady_clock::now();
            checksum          = (checksum * 1099511628211ULL) ^ result;
            samples.push_back(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                            end - begin)
                            .count());
        }

        std::sort(samples.begin(), samples.end());
        const std::size_t p90Index = ((samples.size() - 1U) * 9U) / 10U;
        BenchmarkRecord   record {
                .Library            = std::string(library),
                .Scenario           = std::string(scenario),
                .Entities           = entityCount,
                .Operations         = operationCount,
                .MinimumNanoseconds = samples.front(),
                .MedianNanoseconds  = samples[samples.size() / 2U],
                .P90Nanoseconds     = samples[p90Index],
                .Checksum           = checksum,
        };
        PrintRecord(record);
        return record;
    }

    struct NginState
    {
        NGIN::ECS::World                 World;
        std::vector<NGIN::ECS::EntityId> Entities;
    };

    void PopulateNginMinimal(NginState& state, std::size_t entityCount)
    {
        state.Entities.reserve(entityCount);
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            state.Entities.push_back(state.World.Spawn(
                    Position {static_cast<float>(index), 0.0f},
                    Velocity {1.0f, 0.5f}));
        }
    }

    void PopulateNginMixed(NginState& state, std::size_t entityCount)
    {
        state.Entities.reserve(entityCount);
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            const auto entity = state.World.Spawn(
                    Position {static_cast<float>(index), 0.0f});
            state.Entities.push_back(entity);

            if ((index % 5U) != 0U)
            {
                state.World.Add<Velocity>(
                        entity, Velocity {1.0f, 0.5f});
            }
            if ((index % 3U) != 0U)
            {
                Data data {};
                data.Values[0] = static_cast<float>(index % 17U);
                state.World.Add<Data>(entity, data);
            }
            if ((index % 4U) != 0U)
            {
                state.World.Add<Health>(entity, Health {});
                state.World.Add<Damage>(
                        entity,
                        Damage {0.25f + static_cast<float>(index % 5U)});
                state.World.Add<Sprite>(entity, Sprite {'@'});
            }
        }
    }

    template<std::size_t Bit,
             std::size_t Signature,
             typename Function,
             typename... Tags>
    decltype(auto) WithNginPartitionTags(Function&& function, Tags... tags)
    {
        if constexpr (Bit == 6U)
        {
            return std::forward<Function>(function)(tags...);
        }
        else
        {
            using Partition = std::tuple_element_t<
                    Bit,
                    std::tuple<
                            Partition0,
                            Partition1,
                            Partition2,
                            Partition3,
                            Partition4,
                            Partition5>>;
            if constexpr ((Signature & (1U << Bit)) != 0U)
            {
                return WithNginPartitionTags<Bit + 1U, Signature>(
                        std::forward<Function>(function),
                        tags...,
                        Partition {});
            }
            else
            {
                return WithNginPartitionTags<Bit + 1U, Signature>(
                        std::forward<Function>(function),
                        tags...);
            }
        }
    }

    template<std::size_t Signature>
    [[nodiscard]] NGIN::ECS::EntityId SpawnNginFeatureEntity(
            NGIN::ECS::World& world,
            std::size_t       entityIndex)
    {
        const auto spawn = [&]<typename... Partitions>(Partitions... partitions) {
            constexpr bool rareIntersection = (Signature % 16U) == 0U;
            if constexpr (rareIntersection)
            {
                return world.Spawn(
                        Position {static_cast<float>(entityIndex), 0.0f},
                        FeatureA {},
                        FeatureB {},
                        FeatureC {},
                        FeatureD {},
                        partitions...);
            }
            else if constexpr ((Signature % 4U) == 0U)
            {
                return world.Spawn(
                        Position {static_cast<float>(entityIndex), 0.0f},
                        FeatureB {},
                        FeatureC {},
                        FeatureD {},
                        partitions...);
            }
            else if constexpr ((Signature % 4U) == 1U)
            {
                return world.Spawn(
                        Position {static_cast<float>(entityIndex), 0.0f},
                        FeatureA {},
                        FeatureC {},
                        FeatureD {},
                        partitions...);
            }
            else if constexpr ((Signature % 4U) == 2U)
            {
                return world.Spawn(
                        Position {static_cast<float>(entityIndex), 0.0f},
                        FeatureA {},
                        FeatureB {},
                        FeatureD {},
                        partitions...);
            }
            else
            {
                return world.Spawn(
                        Position {static_cast<float>(entityIndex), 0.0f},
                        FeatureA {},
                        FeatureB {},
                        FeatureC {},
                        partitions...);
            }
        };
        return WithNginPartitionTags<0U, Signature>(spawn);
    }

    template<std::size_t Signature = 0U>
    [[nodiscard]] NGIN::ECS::EntityId SpawnNginFeatureEntity(
            NGIN::ECS::World& world,
            std::size_t       entityIndex,
            std::size_t       signature)
    {
        if (signature == Signature)
        {
            return SpawnNginFeatureEntity<Signature>(world, entityIndex);
        }
        if constexpr (Signature + 1U < kSignatureCount)
        {
            return SpawnNginFeatureEntity<Signature + 1U>(
                    world, entityIndex, signature);
        }
        throw std::out_of_range("Feature signature is outside the benchmark range.");
    }

    void PopulateNginFeatureWorld(NginState& state, std::size_t entityCount)
    {
        state.Entities.reserve(entityCount);
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            const auto signature = index % kSignatureCount;
            state.Entities.push_back(
                    SpawnNginFeatureEntity(state.World, index, signature));
        }
    }

    void PopulateNginExcludedWorld(NginState& state, std::size_t entityCount)
    {
        state.Entities.reserve(entityCount);
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            const auto entity = state.World.Spawn(
                    Position {static_cast<float>(index), 0.0f},
                    Velocity {1.0f, 0.5f});
            state.Entities.push_back(entity);
            if ((index % 20U) != 0U)
            {
                state.World.Add<Sleeping>(entity, Sleeping {});
            }
        }
    }

    void PopulateNginWide(NginState& state, std::size_t entityCount)
    {
        state.Entities.reserve(entityCount);
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            Data data {};
            data.Values[0] = static_cast<float>(index % 17U);
            state.Entities.push_back(state.World.Spawn(
                    Position {static_cast<float>(index), 0.0f},
                    Velocity {1.0f, 0.5f},
                    data,
                    Health {},
                    Damage {0.25f + static_cast<float>(index % 5U)},
                    Sprite {'@'},
                    Rotation {static_cast<float>(index % 360U)},
                    Scale {},
                    Acceleration {},
                    Bounds {},
                    Color {0xFF00FFFFU -
                           static_cast<std::uint32_t>(index % 255U)},
                    Lifetime {10.0f +
                              static_cast<float>(index % 11U)}));
        }
    }

    [[nodiscard]] std::uint64_t RunNginRareConjunction(NginState& state)
    {
        std::uint64_t checksum = 0;
        NGIN::ECS::Query<
                NGIN::ECS::Read<Position>,
                NGIN::ECS::With<FeatureA>,
                NGIN::ECS::With<FeatureB>,
                NGIN::ECS::With<FeatureC>,
                NGIN::ECS::With<FeatureD>>
                query {state.World};
        query.ForEach(
                [&](auto row) {
                    checksum += static_cast<std::uint64_t>(
                            row.template Get<Position>().X);
                });
        return checksum;
    }

    [[nodiscard]] std::uint64_t RunNginExcludedMajority(NginState& state)
    {
        std::uint64_t matched = 0;
        for (std::size_t frame = 0; frame < kStableFramesPerSample; ++frame)
        {
            NGIN::ECS::Query<
                    NGIN::ECS::Write<Position>,
                    NGIN::ECS::Read<Velocity>,
                    NGIN::ECS::Without<Sleeping>>
                    query {state.World};
            query.ForEach(
                    [&](auto row) {
                        auto&       position = row.template Get<Position>();
                        const auto& velocity = row.template Get<Velocity>();
                        position.X += velocity.X;
                        position.Y += velocity.Y;
                        ++matched;
                    });
        }
        return matched;
    }

    template<typename... Features>
    [[nodiscard]] std::uint64_t RunNginFeatureSystem(
            NginState& state,
            float      delta)
    {
        std::uint64_t matched = 0;
        NGIN::ECS::Query<
                NGIN::ECS::Write<Position>,
                NGIN::ECS::With<Features>...>
                query {state.World};
        query.ForEach(
                [&](auto row) {
                    row.template Get<Position>().Y += delta;
                    ++matched;
                });
        return matched;
    }

    [[nodiscard]] std::uint64_t RunNginOverlappingQueries(NginState& state)
    {
        std::uint64_t matched = 0;
        matched += RunNginFeatureSystem<FeatureA, FeatureB>(state, 0.001f);
        matched += RunNginFeatureSystem<FeatureA, FeatureC>(state, 0.002f);
        matched += RunNginFeatureSystem<FeatureA, FeatureD>(state, 0.003f);
        matched += RunNginFeatureSystem<FeatureB, FeatureC>(state, 0.004f);
        matched += RunNginFeatureSystem<FeatureB, FeatureD>(state, 0.005f);
        matched += RunNginFeatureSystem<FeatureC, FeatureD>(state, 0.006f);
        matched +=
                RunNginFeatureSystem<FeatureA, FeatureB, FeatureC>(
                        state, 0.007f);
        matched +=
                RunNginFeatureSystem<FeatureA, FeatureB, FeatureD>(
                        state, 0.008f);
        matched +=
                RunNginFeatureSystem<FeatureA, FeatureC, FeatureD>(
                        state, 0.009f);
        matched +=
                RunNginFeatureSystem<FeatureB, FeatureC, FeatureD>(
                        state, 0.010f);
        return matched;
    }

    [[nodiscard]] std::uint64_t RunNginWideIteration(NginState& state)
    {
        std::uint64_t checksum = 0;
        NGIN::ECS::Query<
                NGIN::ECS::Write<Position>,
                NGIN::ECS::Write<Rotation>,
                NGIN::ECS::Write<Scale>,
                NGIN::ECS::Read<Velocity>,
                NGIN::ECS::Read<Acceleration>,
                NGIN::ECS::Read<Bounds>,
                NGIN::ECS::Read<Color>,
                NGIN::ECS::Read<Lifetime>>
                query {state.World};
        query.ForEach(
                [&](auto row) {
                    auto&       position = row.template Get<Position>();
                    auto&       rotation = row.template Get<Rotation>();
                    auto&       scale    = row.template Get<Scale>();
                    const auto& velocity = row.template Get<Velocity>();
                    const auto& acceleration =
                            row.template Get<Acceleration>();
                    const auto& bounds   = row.template Get<Bounds>();
                    const auto& color    = row.template Get<Color>();
                    const auto& lifetime = row.template Get<Lifetime>();

                    position.X += velocity.X + acceleration.X * 0.5f;
                    position.Y += velocity.Y + acceleration.Y * 0.5f;
                    rotation.Radians += lifetime.Remaining * 0.001f;
                    scale.X += (bounds.MaxX - bounds.MinX) * 0.0001f;
                    scale.Y += (bounds.MaxY - bounds.MinY) * 0.0001f;
                    checksum += color.Rgba & 0xFFU;
                    ++checksum;
                });
        return checksum;
    }

    [[nodiscard]] std::uint64_t RunNginMovement(NginState& state)
    {
        std::uint64_t matched = 0;
        NGIN::ECS::Query<
                NGIN::ECS::Write<Position>,
                NGIN::ECS::Read<Velocity>>
                query {state.World};
        query.ForEach(
                [&](auto row) {
                    auto&       position = row.template Get<Position>();
                    const auto& velocity = row.template Get<Velocity>();
                    position.X += velocity.X;
                    position.Y += velocity.Y;
                    ++matched;
                });
        return matched;
    }

    [[nodiscard]] std::uint64_t RunNginMixedSystems(NginState& state)
    {
        std::uint64_t checksum = 0;

        {
            NGIN::ECS::Query<
                    NGIN::ECS::Write<Position>,
                    NGIN::ECS::Read<Velocity>>
                    query {state.World};
            query.ForEach(
                    [](auto row) {
                        auto&       position = row.template Get<Position>();
                        const auto& velocity = row.template Get<Velocity>();
                        position.X += velocity.X * (1.0f / 60.0f);
                        position.Y += velocity.Y * (1.0f / 60.0f);
                    });
        }

        {
            NGIN::ECS::Query<NGIN::ECS::Write<Data>> query {state.World};
            query.ForEach(
                    [](auto row) {
                        auto& data = row.template Get<Data>();
                        for (std::size_t index = 0;
                             index < data.Values.size();
                             ++index)
                        {
                            data.Values[index] +=
                                    static_cast<float>(index) * 0.01f;
                        }
                    });
        }

        {
            NGIN::ECS::Query<
                    NGIN::ECS::Write<Position>,
                    NGIN::ECS::Read<Data>>
                    query {state.World};
            query.ForEach(
                    [](auto row) {
                        auto&       position = row.template Get<Position>();
                        const auto& data     = row.template Get<Data>();
                        position.Y += data.Values[0] * 0.001f;
                    });
        }

        {
            NGIN::ECS::Query<NGIN::ECS::Write<Health>> query {state.World};
            query.ForEach(
                    [](auto row) {
                        auto& health = row.template Get<Health>();
                        health.Current =
                                (std::min) (health.Maximum, health.Current + 0.1f);
                    });
        }

        {
            NGIN::ECS::Query<
                    NGIN::ECS::Write<Health>,
                    NGIN::ECS::Read<Damage>>
                    query {state.World};
            query.ForEach(
                    [](auto row) {
                        auto& health = row.template Get<Health>();
                        health.Current -= row.template Get<Damage>().Value;
                        health.Alive = health.Current > 0.0f;
                    });
        }

        {
            NGIN::ECS::Query<
                    NGIN::ECS::Write<Sprite>,
                    NGIN::ECS::Read<Health>>
                    query {state.World};
            query.ForEach(
                    [](auto row) {
                        auto&       sprite = row.template Get<Sprite>();
                        const auto& health = row.template Get<Health>();
                        sprite.Glyph =
                                !health.Alive ? 'x'
                                              : (health.Current <
                                                                 health.Maximum * 0.5f
                                                         ? '!'
                                                         : '@');
                    });
        }

        {
            NGIN::ECS::Query<
                    NGIN::ECS::Read<Position>,
                    NGIN::ECS::Read<Sprite>>
                    query {state.World};
            query.ForEach(
                    [&](auto row) {
                        const auto& position = row.template Get<Position>();
                        const auto& sprite   = row.template Get<Sprite>();
                        checksum += static_cast<std::uint64_t>(position.X);
                        checksum += static_cast<std::uint64_t>(
                                static_cast<unsigned char>(sprite.Glyph));
                    });
        }

        return checksum;
    }

    void BenchmarkNgin(const BenchmarkConfig&        config,
                       std::size_t                   entityCount,
                       std::vector<BenchmarkRecord>& records)
    {
        constexpr std::string_view library = "NGIN.ECS";

        records.push_back(MeasureFresh(
                library,
                "create.two_components",
                entityCount,
                entityCount,
                config,
                []() {
                    return std::make_unique<NginState>();
                },
                [=](NginState& state) {
                    for (std::size_t index = 0; index < entityCount; ++index)
                    {
                        (void) state.World.Spawn(
                                Position {static_cast<float>(index), 0.0f},
                                Velocity {1.0f, 0.5f});
                    }
                    return state.World.AliveCount();
                }));

        records.push_back(MeasureFresh(
                library,
                "destroy.two_components",
                entityCount,
                entityCount,
                config,
                [=]() {
                    auto state = std::make_unique<NginState>();
                    PopulateNginMinimal(*state, entityCount);
                    return state;
                },
                [](NginState& state) {
                    for (const auto entity: state.Entities)
                    {
                        state.World.Despawn(entity);
                    }
                    return state.World.AliveCount();
                }));

        records.push_back(MeasureStable(
                library,
                "get.two_components",
                entityCount,
                entityCount,
                config,
                [=]() {
                    auto state = std::make_unique<NginState>();
                    PopulateNginMinimal(*state, entityCount);
                    return state;
                },
                [](NginState& state) {
                    const auto&   world    = state.World;
                    std::uint64_t checksum = 0;
                    for (const auto entity: state.Entities)
                    {
                        checksum += static_cast<std::uint64_t>(
                                world.Get<Position>(entity).X);
                        checksum += static_cast<std::uint64_t>(
                                world.Get<Velocity>(entity).X);
                    }
                    return checksum;
                }));

        records.push_back(MeasureStable(
                library,
                "add_remove.velocity",
                entityCount,
                entityCount * 2U,
                config,
                [=]() {
                    auto state = std::make_unique<NginState>();
                    PopulateNginMinimal(*state, entityCount);
                    return state;
                },
                [](NginState& state) {
                    for (const auto entity: state.Entities)
                    {
                        (void) state.World.Remove<Velocity>(entity);
                        state.World.Add<Velocity>(entity, Velocity {1.0f, 0.5f});
                    }
                    return state.World.AliveCount();
                }));

        records.push_back(MeasureStable(
                library,
                "iterate.fragmented_movement",
                entityCount,
                MovingEntityCount(entityCount),
                config,
                [=]() {
                    auto state = std::make_unique<NginState>();
                    PopulateNginMixed(*state, entityCount);
                    return state;
                },
                [](NginState& state) {
                    return RunNginMovement(state);
                }));

        records.push_back(MeasureStable(
                library,
                "update.mixed_seven_systems",
                entityCount,
                MixedSystemOperationCount(entityCount),
                config,
                [=]() {
                    auto state = std::make_unique<NginState>();
                    PopulateNginMixed(*state, entityCount);
                    return state;
                },
                [](NginState& state) {
                    return RunNginMixedSystems(state);
                }));

        records.push_back(MeasureStable(
                library,
                "query.rare_conjunction",
                entityCount,
                RareConjunctionCount(entityCount),
                config,
                [=]() {
                    auto state = std::make_unique<NginState>();
                    PopulateNginFeatureWorld(*state, entityCount);
                    return state;
                },
                [](NginState& state) {
                    return RunNginRareConjunction(state);
                }));

        records.push_back(MeasureStable(
                library,
                "query.excluded_majority",
                entityCount,
                ActiveEntityCount(entityCount) * kStableFramesPerSample,
                config,
                [=]() {
                    auto state = std::make_unique<NginState>();
                    PopulateNginExcludedWorld(*state, entityCount);
                    return state;
                },
                [](NginState& state) {
                    return RunNginExcludedMajority(state);
                }));

        records.push_back(MeasureStable(
                library,
                "frame.overlapping_queries",
                entityCount,
                OverlappingSystemOperationCount(entityCount),
                config,
                [=]() {
                    auto state = std::make_unique<NginState>();
                    PopulateNginFeatureWorld(*state, entityCount);
                    return state;
                },
                [](NginState& state) {
                    return RunNginOverlappingQueries(state);
                }));

        records.push_back(MeasureStable(
                library,
                "iterate.wide_components",
                entityCount,
                entityCount,
                config,
                [=]() {
                    auto state = std::make_unique<NginState>();
                    PopulateNginWide(*state, entityCount);
                    return state;
                },
                [](NginState& state) {
                    return RunNginWideIteration(state);
                }));

        records.push_back(MeasureFresh(
                library,
                "destroy.wide_archetype",
                entityCount,
                entityCount,
                config,
                [=]() {
                    auto state = std::make_unique<NginState>();
                    PopulateNginWide(*state, entityCount);
                    return state;
                },
                [](NginState& state) {
                    for (const auto entity: state.Entities)
                    {
                        state.World.Despawn(entity);
                    }
                    return state.World.AliveCount();
                }));
    }

    struct EnttState
    {
        entt::registry            Registry;
        std::vector<entt::entity> Entities;
    };

    void PopulateEnttMinimal(EnttState& state, std::size_t entityCount)
    {
        state.Entities.reserve(entityCount);
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            const auto entity = state.Registry.create();
            state.Registry.emplace<Position>(
                    entity, Position {static_cast<float>(index), 0.0f});
            state.Registry.emplace<Velocity>(
                    entity, Velocity {1.0f, 0.5f});
            state.Entities.push_back(entity);
        }
    }

    void PopulateEnttMixed(EnttState& state, std::size_t entityCount)
    {
        state.Entities.reserve(entityCount);
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            const auto entity = state.Registry.create();
            state.Entities.push_back(entity);
            state.Registry.emplace<Position>(
                    entity, Position {static_cast<float>(index), 0.0f});

            if ((index % 5U) != 0U)
            {
                state.Registry.emplace<Velocity>(
                        entity, Velocity {1.0f, 0.5f});
            }
            if ((index % 3U) != 0U)
            {
                Data data {};
                data.Values[0] = static_cast<float>(index % 17U);
                state.Registry.emplace<Data>(entity, data);
            }
            if ((index % 4U) != 0U)
            {
                state.Registry.emplace<Health>(entity, Health {});
                state.Registry.emplace<Damage>(
                        entity,
                        Damage {0.25f + static_cast<float>(index % 5U)});
                state.Registry.emplace<Sprite>(entity, Sprite {'@'});
            }
        }
    }

    void PopulateEnttFeatureWorld(EnttState& state, std::size_t entityCount)
    {
        state.Entities.reserve(entityCount);
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            const auto entity = state.Registry.create();
            state.Entities.push_back(entity);
            state.Registry.emplace<Position>(
                    entity, Position {static_cast<float>(index), 0.0f});

            const auto features = FeaturesFor(index);
            if (features.A)
            {
                state.Registry.emplace<FeatureA>(entity);
            }
            if (features.B)
            {
                state.Registry.emplace<FeatureB>(entity);
            }
            if (features.C)
            {
                state.Registry.emplace<FeatureC>(entity);
            }
            if (features.D)
            {
                state.Registry.emplace<FeatureD>(entity);
            }

            const auto signature = index % kSignatureCount;
            if ((signature & (1U << 0U)) != 0U)
            {
                state.Registry.emplace<Partition0>(entity);
            }
            if ((signature & (1U << 1U)) != 0U)
            {
                state.Registry.emplace<Partition1>(entity);
            }
            if ((signature & (1U << 2U)) != 0U)
            {
                state.Registry.emplace<Partition2>(entity);
            }
            if ((signature & (1U << 3U)) != 0U)
            {
                state.Registry.emplace<Partition3>(entity);
            }
            if ((signature & (1U << 4U)) != 0U)
            {
                state.Registry.emplace<Partition4>(entity);
            }
            if ((signature & (1U << 5U)) != 0U)
            {
                state.Registry.emplace<Partition5>(entity);
            }
        }
    }

    void PopulateEnttExcludedWorld(EnttState& state, std::size_t entityCount)
    {
        state.Entities.reserve(entityCount);
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            const auto entity = state.Registry.create();
            state.Entities.push_back(entity);
            state.Registry.emplace<Position>(
                    entity, Position {static_cast<float>(index), 0.0f});
            state.Registry.emplace<Velocity>(
                    entity, Velocity {1.0f, 0.5f});
            if ((index % 20U) != 0U)
            {
                state.Registry.emplace<Sleeping>(entity);
            }
        }
    }

    void PopulateEnttWide(EnttState& state, std::size_t entityCount)
    {
        state.Entities.reserve(entityCount);
        for (std::size_t index = 0; index < entityCount; ++index)
        {
            const auto entity = state.Registry.create();
            state.Entities.push_back(entity);

            Data data {};
            data.Values[0] = static_cast<float>(index % 17U);
            state.Registry.emplace<Position>(
                    entity, Position {static_cast<float>(index), 0.0f});
            state.Registry.emplace<Velocity>(
                    entity, Velocity {1.0f, 0.5f});
            state.Registry.emplace<Data>(entity, data);
            state.Registry.emplace<Health>(entity, Health {});
            state.Registry.emplace<Damage>(
                    entity,
                    Damage {0.25f + static_cast<float>(index % 5U)});
            state.Registry.emplace<Sprite>(entity, Sprite {'@'});
            state.Registry.emplace<Rotation>(
                    entity,
                    Rotation {static_cast<float>(index % 360U)});
            state.Registry.emplace<Scale>(entity, Scale {});
            state.Registry.emplace<Acceleration>(entity, Acceleration {});
            state.Registry.emplace<Bounds>(entity, Bounds {});
            state.Registry.emplace<Color>(
                    entity,
                    Color {0xFF00FFFFU -
                           static_cast<std::uint32_t>(index % 255U)});
            state.Registry.emplace<Lifetime>(
                    entity,
                    Lifetime {10.0f +
                              static_cast<float>(index % 11U)});
        }
    }

    [[nodiscard]] std::uint64_t RunEnttRareConjunction(EnttState& state)
    {
        std::uint64_t checksum = 0;
        state.Registry
                .view<
                        const Position,
                        FeatureA,
                        FeatureB,
                        FeatureC,
                        FeatureD>()
                .each(
                        [&](const Position& position) {
                            checksum += static_cast<std::uint64_t>(position.X);
                        });
        return checksum;
    }

    [[nodiscard]] std::uint64_t RunEnttRareConjunctionGroup(
            EnttState& state)
    {
        std::uint64_t checksum = 0;
        state.Registry
                .group<Position>(
                        entt::get<FeatureA, FeatureB, FeatureC, FeatureD>)
                .each(
                        [&](const Position& position) {
                            checksum += static_cast<std::uint64_t>(position.X);
                        });
        return checksum;
    }

    [[nodiscard]] std::uint64_t RunEnttExcludedMajority(EnttState& state)
    {
        std::uint64_t matched = 0;
        for (std::size_t frame = 0; frame < kStableFramesPerSample; ++frame)
        {
            state.Registry
                    .view<Position, const Velocity>(
                            entt::exclude<Sleeping>)
                    .each(
                            [&](Position&       position,
                                const Velocity& velocity) {
                                position.X += velocity.X;
                                position.Y += velocity.Y;
                                ++matched;
                            });
        }
        return matched;
    }

    [[nodiscard]] std::uint64_t RunEnttExcludedMajorityGroup(
            EnttState& state)
    {
        std::uint64_t matched = 0;
        for (std::size_t frame = 0; frame < kStableFramesPerSample; ++frame)
        {
            state.Registry
                    .group<Position>(
                            entt::get<const Velocity>,
                            entt::exclude<Sleeping>)
                    .each(
                            [&](Position&       position,
                                const Velocity& velocity) {
                                position.X += velocity.X;
                                position.Y += velocity.Y;
                                ++matched;
                            });
        }
        return matched;
    }

    template<typename... Features>
    [[nodiscard]] std::uint64_t RunEnttFeatureSystem(
            EnttState& state,
            float      delta)
    {
        std::uint64_t matched = 0;
        state.Registry.view<Position, Features...>().each(
                [&](Position& position) {
                    position.Y += delta;
                    ++matched;
                });
        return matched;
    }

    [[nodiscard]] std::uint64_t RunEnttOverlappingQueries(EnttState& state)
    {
        std::uint64_t matched = 0;
        matched += RunEnttFeatureSystem<FeatureA, FeatureB>(state, 0.001f);
        matched += RunEnttFeatureSystem<FeatureA, FeatureC>(state, 0.002f);
        matched += RunEnttFeatureSystem<FeatureA, FeatureD>(state, 0.003f);
        matched += RunEnttFeatureSystem<FeatureB, FeatureC>(state, 0.004f);
        matched += RunEnttFeatureSystem<FeatureB, FeatureD>(state, 0.005f);
        matched += RunEnttFeatureSystem<FeatureC, FeatureD>(state, 0.006f);
        matched +=
                RunEnttFeatureSystem<FeatureA, FeatureB, FeatureC>(
                        state, 0.007f);
        matched +=
                RunEnttFeatureSystem<FeatureA, FeatureB, FeatureD>(
                        state, 0.008f);
        matched +=
                RunEnttFeatureSystem<FeatureA, FeatureC, FeatureD>(
                        state, 0.009f);
        matched +=
                RunEnttFeatureSystem<FeatureB, FeatureC, FeatureD>(
                        state, 0.010f);
        return matched;
    }

    template<typename Range>
    [[nodiscard]] std::uint64_t RunEnttWideRange(Range&& range)
    {
        std::uint64_t checksum = 0;
        range.each(
                [&](Position&           position,
                    Rotation&           rotation,
                    Scale&              scale,
                    const Velocity&     velocity,
                    const Acceleration& acceleration,
                    const Bounds&       bounds,
                    const Color&        color,
                    const Lifetime&     lifetime) {
                    position.X += velocity.X + acceleration.X * 0.5f;
                    position.Y += velocity.Y + acceleration.Y * 0.5f;
                    rotation.Radians += lifetime.Remaining * 0.001f;
                    scale.X += (bounds.MaxX - bounds.MinX) * 0.0001f;
                    scale.Y += (bounds.MaxY - bounds.MinY) * 0.0001f;
                    checksum += color.Rgba & 0xFFU;
                    ++checksum;
                });
        return checksum;
    }

    [[nodiscard]] std::uint64_t RunEnttWideIteration(EnttState& state)
    {
        auto view = state.Registry.view<
                Position,
                Rotation,
                Scale,
                const Velocity,
                const Acceleration,
                const Bounds,
                const Color,
                const Lifetime>();
        return RunEnttWideRange(view);
    }

    [[nodiscard]] std::uint64_t RunEnttWideIterationGroup(EnttState& state)
    {
        auto group = state.Registry.group<
                Position,
                Rotation,
                Scale,
                Velocity,
                Acceleration,
                Bounds,
                Color,
                Lifetime>();
        return RunEnttWideRange(group);
    }

    [[nodiscard]] std::uint64_t RunEnttMovement(EnttState& state)
    {
        std::uint64_t matched = 0;
        auto          view =
                state.Registry.view<Position, const Velocity>();
        view.each(
                [&](Position& position, const Velocity& velocity) {
                    position.X += velocity.X;
                    position.Y += velocity.Y;
                    ++matched;
                });
        return matched;
    }

    [[nodiscard]] std::uint64_t RunEnttMixedSystems(EnttState& state)
    {
        std::uint64_t checksum = 0;

        state.Registry.view<Position, const Velocity>().each(
                [](Position& position, const Velocity& velocity) {
                    position.X += velocity.X * (1.0f / 60.0f);
                    position.Y += velocity.Y * (1.0f / 60.0f);
                });

        state.Registry.view<Data>().each(
                [](Data& data) {
                    for (std::size_t index = 0;
                         index < data.Values.size();
                         ++index)
                    {
                        data.Values[index] +=
                                static_cast<float>(index) * 0.01f;
                    }
                });

        state.Registry.view<Position, const Data>().each(
                [](Position& position, const Data& data) {
                    position.Y += data.Values[0] * 0.001f;
                });

        state.Registry.view<Health>().each(
                [](Health& health) {
                    health.Current =
                            (std::min) (health.Maximum, health.Current + 0.1f);
                });

        state.Registry.view<Health, const Damage>().each(
                [](Health& health, const Damage& damage) {
                    health.Current -= damage.Value;
                    health.Alive = health.Current > 0.0f;
                });

        state.Registry.view<Sprite, const Health>().each(
                [](Sprite& sprite, const Health& health) {
                    sprite.Glyph =
                            !health.Alive
                                    ? 'x'
                                    : (health.Current < health.Maximum * 0.5f ? '!' : '@');
                });

        state.Registry.view<const Position, const Sprite>().each(
                [&](const Position& position, const Sprite& sprite) {
                    checksum += static_cast<std::uint64_t>(position.X);
                    checksum += static_cast<std::uint64_t>(
                            static_cast<unsigned char>(sprite.Glyph));
                });

        return checksum;
    }

    void BenchmarkEntt(const BenchmarkConfig&        config,
                       std::size_t                   entityCount,
                       std::vector<BenchmarkRecord>& records)
    {
        constexpr std::string_view library = "EnTT";

        records.push_back(MeasureFresh(
                library,
                "create.two_components",
                entityCount,
                entityCount,
                config,
                []() {
                    return std::make_unique<EnttState>();
                },
                [=](EnttState& state) {
                    for (std::size_t index = 0; index < entityCount; ++index)
                    {
                        const auto entity = state.Registry.create();
                        state.Registry.emplace<Position>(
                                entity,
                                Position {static_cast<float>(index), 0.0f});
                        state.Registry.emplace<Velocity>(
                                entity, Velocity {1.0f, 0.5f});
                    }
                    return static_cast<std::uint64_t>(entityCount);
                }));

        records.push_back(MeasureFresh(
                library,
                "destroy.two_components",
                entityCount,
                entityCount,
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttMinimal(*state, entityCount);
                    return state;
                },
                [](EnttState& state) {
                    for (const auto entity: state.Entities)
                    {
                        state.Registry.destroy(entity);
                    }
                    return std::uint64_t {0};
                }));

        records.push_back(MeasureStable(
                library,
                "get.two_components",
                entityCount,
                entityCount,
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttMinimal(*state, entityCount);
                    return state;
                },
                [](EnttState& state) {
                    const auto&   registry = state.Registry;
                    std::uint64_t checksum = 0;
                    for (const auto entity: state.Entities)
                    {
                        checksum += static_cast<std::uint64_t>(
                                registry.get<Position>(entity).X);
                        checksum += static_cast<std::uint64_t>(
                                registry.get<Velocity>(entity).X);
                    }
                    return checksum;
                }));

        records.push_back(MeasureStable(
                library,
                "add_remove.velocity",
                entityCount,
                entityCount * 2U,
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttMinimal(*state, entityCount);
                    return state;
                },
                [](EnttState& state) {
                    for (const auto entity: state.Entities)
                    {
                        state.Registry.remove<Velocity>(entity);
                        state.Registry.emplace<Velocity>(
                                entity, Velocity {1.0f, 0.5f});
                    }
                    return static_cast<std::uint64_t>(state.Entities.size());
                }));

        records.push_back(MeasureStable(
                library,
                "iterate.fragmented_movement",
                entityCount,
                MovingEntityCount(entityCount),
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttMixed(*state, entityCount);
                    return state;
                },
                [](EnttState& state) {
                    return RunEnttMovement(state);
                }));

        records.push_back(MeasureStable(
                library,
                "update.mixed_seven_systems",
                entityCount,
                MixedSystemOperationCount(entityCount),
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttMixed(*state, entityCount);
                    return state;
                },
                [](EnttState& state) {
                    return RunEnttMixedSystems(state);
                }));

        records.push_back(MeasureStable(
                library,
                "query.rare_conjunction",
                entityCount,
                RareConjunctionCount(entityCount),
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttFeatureWorld(*state, entityCount);
                    return state;
                },
                [](EnttState& state) {
                    return RunEnttRareConjunction(state);
                }));

        records.push_back(MeasureStable(
                library,
                "query.excluded_majority",
                entityCount,
                ActiveEntityCount(entityCount) * kStableFramesPerSample,
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttExcludedWorld(*state, entityCount);
                    return state;
                },
                [](EnttState& state) {
                    return RunEnttExcludedMajority(state);
                }));

        records.push_back(MeasureStable(
                library,
                "frame.overlapping_queries",
                entityCount,
                OverlappingSystemOperationCount(entityCount),
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttFeatureWorld(*state, entityCount);
                    return state;
                },
                [](EnttState& state) {
                    return RunEnttOverlappingQueries(state);
                }));

        records.push_back(MeasureStable(
                library,
                "iterate.wide_components",
                entityCount,
                entityCount,
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttWide(*state, entityCount);
                    return state;
                },
                [](EnttState& state) {
                    return RunEnttWideIteration(state);
                }));

        records.push_back(MeasureFresh(
                library,
                "destroy.wide_archetype",
                entityCount,
                entityCount,
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttWide(*state, entityCount);
                    return state;
                },
                [](EnttState& state) {
                    for (const auto entity: state.Entities)
                    {
                        state.Registry.destroy(entity);
                    }
                    return std::uint64_t {0};
                }));
    }

    void BenchmarkEnttGroups(
            const BenchmarkConfig&        config,
            std::size_t                   entityCount,
            std::vector<BenchmarkRecord>& records)
    {
        constexpr std::string_view library = "EnTT.group";

        records.push_back(MeasureStable(
                library,
                "query.rare_conjunction",
                entityCount,
                RareConjunctionCount(entityCount),
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttFeatureWorld(*state, entityCount);
                    (void) state->Registry.group<Position>(
                            entt::get<
                                    FeatureA,
                                    FeatureB,
                                    FeatureC,
                                    FeatureD>);
                    return state;
                },
                [](EnttState& state) {
                    return RunEnttRareConjunctionGroup(state);
                }));

        records.push_back(MeasureStable(
                library,
                "query.excluded_majority",
                entityCount,
                ActiveEntityCount(entityCount) * kStableFramesPerSample,
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttExcludedWorld(*state, entityCount);
                    (void) state->Registry.group<Position>(
                            entt::get<const Velocity>,
                            entt::exclude<Sleeping>);
                    return state;
                },
                [](EnttState& state) {
                    return RunEnttExcludedMajorityGroup(state);
                }));

        records.push_back(MeasureStable(
                library,
                "iterate.wide_components",
                entityCount,
                entityCount,
                config,
                [=]() {
                    auto state = std::make_unique<EnttState>();
                    PopulateEnttWide(*state, entityCount);
                    (void) state->Registry.group<
                            Position,
                            Rotation,
                            Scale,
                            Velocity,
                            Acceleration,
                            Bounds,
                            Color,
                            Lifetime>();
                    return state;
                },
                [](EnttState& state) {
                    return RunEnttWideIterationGroup(state);
                }));
    }

    void PrintComparison(const std::vector<BenchmarkRecord>& records)
    {
        std::cout << "\nComparison by median nanoseconds per operation "
                     "(lower is faster)\n";
        std::cout << std::left << std::setw(31) << "Scenario"
                  << std::right << std::setw(11) << "Entities"
                  << std::setw(15) << "Competitor"
                  << std::setw(15) << "NGIN.ECS"
                  << std::setw(15) << "Other"
                  << std::setw(15) << "NGIN/Other" << '\n';

        for (const auto& ngin: records)
        {
            if (ngin.Library != "NGIN.ECS")
            {
                continue;
            }

            for (const auto& competitor: records)
            {
                if (competitor.Library == "NGIN.ECS" ||
                    competitor.Scenario != ngin.Scenario ||
                    competitor.Entities != ngin.Entities)
                {
                    continue;
                }
                if (ngin.Checksum != competitor.Checksum)
                {
                    throw std::runtime_error(
                            "Comparison checksum mismatch for " +
                            ngin.Scenario + " between NGIN.ECS and " +
                            competitor.Library + " at " +
                            std::to_string(ngin.Entities) + " entities.");
                }

                const double nginPerOperation =
                        static_cast<double>(ngin.MedianNanoseconds) /
                        static_cast<double>(ngin.Operations);
                const double competitorPerOperation =
                        static_cast<double>(competitor.MedianNanoseconds) /
                        static_cast<double>(competitor.Operations);
                const double ratio =
                        nginPerOperation / competitorPerOperation;

                std::cout << std::left << std::setw(31) << ngin.Scenario
                          << std::right << std::setw(11) << ngin.Entities
                          << std::setw(15) << competitor.Library
                          << std::setw(15) << std::fixed
                          << std::setprecision(2) << nginPerOperation
                          << std::setw(15) << competitorPerOperation
                          << std::setw(14) << ratio << "x\n";
            }
        }
    }
}// namespace

int main(int argc, char** argv)
{
    try
    {
        const auto config = ParseArguments(argc, argv);
        std::cout << "NGIN.ECS versus EnTT comparison benchmark\n"
                  << "EnTT " << ENTT_VERSION
                  << "; setup excluded from timed regions; "
                  << config.WarmupRuns << " warmup and "
                  << config.MeasuredRuns << " measured runs.\n"
                  << "{\"type\":\"metadata\",\"schema\":1,"
                     "\"ngin_ecs_version\":\"0.4.0\","
                     "\"entt_version\":\""
                  << ENTT_VERSION << "\",\"warmup_runs\":"
                  << config.WarmupRuns << ",\"measured_runs\":"
                  << config.MeasuredRuns << "}\n";

        std::vector<BenchmarkRecord> records;
        records.reserve(config.EntityCounts.size() * 25U);
        for (const auto entityCount: config.EntityCounts)
        {
            std::cout << "\nRunning " << entityCount << " entities\n";
            BenchmarkNgin(config, entityCount, records);
            BenchmarkEntt(config, entityCount, records);
            BenchmarkEnttGroups(config, entityCount, records);
        }

        PrintComparison(records);
        return 0;
    } catch (const std::exception& error)
    {
        std::cerr << "ECS comparison benchmark failed: "
                  << error.what() << '\n';
        return 1;
    }
}
