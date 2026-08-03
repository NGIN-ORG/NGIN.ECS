# NGIN.ECS

`NGIN.ECS` is a C++23 entity-component-system library for games, simulations,
and tools. Components are plain types; system parameters declare what each
system reads and writes.

```cpp
#include <NGIN/ECS/ECS.hpp>

struct Position { float x; };
struct Velocity { float x; };

int main() {
    using namespace NGIN::ECS;
    Simulation simulation{SimulationConfig{.FixedDeltaTime = 0.0}};
    auto entity = simulation.Spawn(Position{}, Velocity{2.0f});

    simulation.Schedule(Update).Each(
        "Move",
        [](Position& position, const Velocity& velocity, const FrameInfo& frame) {
            position.x += velocity.x * static_cast<float>(frame.DeltaTime);
        });

    simulation.Step(FrameInfo{.DeltaTime = 1.0});
    return simulation.Get<Position>(entity).x == 2.0f ? 0 : 1;
}
```

## Model

- `World` owns entities and components in archetype storage.
- `Query` selects component combinations.
- `Schedule` describes work, access, and ordering.
- `Executor` runs compatible work.
- `Simulation` owns frames, fixed steps, resources, events, and schedules.

Parallel execution is opt in and derived from declared access. Low-level world,
query, schedule, and chunk APIs remain available.

## Start here

1. [Quick start](docs/QuickStart.md)
2. [Systems](docs/Systems.md)
3. [Simulation](docs/Simulation.md)
4. [Documentation index](docs/README.md)

## Install

```cmake
find_package(NGINECS 0.4 CONFIG REQUIRED)
target_link_libraries(MyGame PRIVATE NGIN::ECS)
```

NGIN.ECS 0.4 requires CMake 3.20 or newer, C++23, and NGIN.Base 0.1.x.
Binary compatibility is not promised before 1.0. See the
[migration guide](docs/Migration.md) when moving from the earlier Scheduler
API.
