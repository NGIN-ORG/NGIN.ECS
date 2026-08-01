#include <NGIN/ECS/Commands.hpp>
#include <NGIN/ECS/Diagnostics.hpp>
#include <NGIN/ECS/Entity.hpp>
#include <NGIN/ECS/Query.hpp>
#include <NGIN/ECS/Schedule.hpp>
#include <NGIN/ECS/Simulation.hpp>
#include <NGIN/ECS/TypeRegistry.hpp>
#include <NGIN/ECS/World.hpp>

struct Position
{
    int Value;
};

int main()
{
    NGIN::ECS::Simulation simulation {
        NGIN::ECS::SimulationConfig {.FixedDeltaTime = 0.0}};
    const auto entity = simulation.Spawn(Position {1});
    (void)simulation.Schedule(NGIN::ECS::Update).Each(
        "Increment",
        [](Position& position, const NGIN::ECS::FrameInfo& frame) {
            position.Value += static_cast<int>(frame.DeltaTime);
        });
    (void)simulation.Step(NGIN::ECS::FrameInfo {.DeltaTime = 2.0});
    return simulation.GetWorld().IsAlive(entity) &&
                   simulation.Get<Position>(entity).Value == 3
               ? 0
               : 1;
}
