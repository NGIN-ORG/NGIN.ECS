/// @file RandomizedWorldTests.cpp
/// @brief Deterministic model-based structural operation coverage.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/Query.hpp>
#include <NGIN/ECS/World.hpp>

#include <array>
#include <cstdint>
#include <random>
#include <vector>

namespace
{
    struct Position
    {
        int Value {0};
    };

    struct Velocity
    {
        int Value {0};
    };

    struct ModelEntity
    {
        NGIN::ECS::EntityId Entity {};
        bool Alive {false};
        int PositionValue {0};
        bool HasVelocity {false};
        int VelocityValue {0};
    };
}

TEST_CASE("Random structural sequences match a reference model",
          "[ECS][Randomized]")
{
    constexpr std::array<std::uint32_t, 8> seeds {
        0x4E47494EU,
        0x00000001U,
        0x13579BDFU,
        0x2468ACE0U,
        0x7FFFFFFFU,
        0x80000000U,
        0xDEADBEEFU,
        0xFFFFFFFFU,
    };

    for (const auto seed : seeds)
    {
        DYNAMIC_SECTION("seed=" << seed)
        {
            std::mt19937 random(seed);
            NGIN::ECS::World world;
            std::vector<ModelEntity> model;

            const auto verify = [&]() {
                NGIN::UInt64 alive = 0;
                NGIN::UIntSize positions = 0;
                NGIN::UIntSize velocities = 0;
                for (const auto& expected : model)
                {
                    CHECK(world.IsAlive(expected.Entity) == expected.Alive);
                    if (!expected.Alive)
                    {
                        continue;
                    }

                    ++alive;
                    CHECK(world.Has<Position>(expected.Entity));
                    CHECK(world.Get<Position>(expected.Entity).Value ==
                          expected.PositionValue);
                    CHECK(world.Has<Velocity>(expected.Entity) ==
                          expected.HasVelocity);
                    if (expected.HasVelocity)
                    {
                        CHECK(world.Get<Velocity>(expected.Entity).Value ==
                              expected.VelocityValue);
                    }
                }

                NGIN::ECS::Query<NGIN::ECS::Read<Position>> positionQuery {world};
                positionQuery.ForEach([&](auto) { ++positions; });
                NGIN::ECS::Query<NGIN::ECS::Read<Velocity>> velocityQuery {world};
                velocityQuery.ForEach([&](auto) { ++velocities; });

                CHECK(world.AliveCount() == alive);
                CHECK(positions == alive);

                NGIN::UIntSize expectedVelocities = 0;
                for (const auto& expected : model)
                {
                    expectedVelocities +=
                        expected.Alive && expected.HasVelocity ? 1U : 0U;
                }
                CHECK(velocities == expectedVelocities);
            };

            for (int step = 0; step < 2000; ++step)
            {
                const auto operation = random() % 7U;
                if (operation == 0 || model.empty())
                {
                    const int position = static_cast<int>(random() % 10000U);
                    const bool withVelocity = (random() & 1U) != 0;
                    if (withVelocity)
                    {
                        const int velocity = static_cast<int>(random() % 1000U);
                        model.push_back(ModelEntity {
                            .Entity = world.Spawn(
                                Position {position},
                                Velocity {velocity}),
                            .Alive = true,
                            .PositionValue = position,
                            .HasVelocity = true,
                            .VelocityValue = velocity,
                        });
                    }
                    else
                    {
                        model.push_back(ModelEntity {
                            .Entity = world.Spawn(Position {position}),
                            .Alive = true,
                            .PositionValue = position,
                        });
                    }
                }
                else if (operation == 6)
                {
                    world.Clear();
                    for (auto& expected : model)
                    {
                        expected.Alive = false;
                    }
                }
                else
                {
                    auto& expected = model[random() % model.size()];
                    if (!expected.Alive)
                    {
                        continue;
                    }

                    switch (operation)
                    {
                    case 1:
                        world.Despawn(expected.Entity);
                        expected.Alive = false;
                        break;
                    case 2:
                        if (!expected.HasVelocity)
                        {
                            expected.VelocityValue =
                                static_cast<int>(random() % 1000U);
                            world.Add<Velocity>(
                                expected.Entity,
                                Velocity {expected.VelocityValue});
                            expected.HasVelocity = true;
                        }
                        break;
                    case 3:
                        if (expected.HasVelocity)
                        {
                            CHECK(world.Remove<Velocity>(expected.Entity));
                            expected.HasVelocity = false;
                        }
                        break;
                    case 4:
                        expected.PositionValue =
                            static_cast<int>(random() % 10000U);
                        world.Set<Position>(
                            expected.Entity,
                            Position {expected.PositionValue});
                        break;
                    case 5:
                        if (expected.HasVelocity)
                        {
                            expected.VelocityValue += 1;
                            world.GetMutable<Velocity>(expected.Entity).Value += 1;
                        }
                        break;
                    default:
                        break;
                    }
                }

                if ((step % 25) == 0)
                {
                    verify();
                }
            }

            verify();
        }
    }
}
