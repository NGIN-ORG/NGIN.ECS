# NGIN.ECS

Build worlds out of small C++ types, then write the rules that make them move.

NGIN.ECS is a C++23 entity-component-system library designed for games,
simulations, and tools that need predictable data flow without framework
ceremony.

```cpp
#include <NGIN/ECS/ECS.hpp>

struct Position { float X; float Y; };
struct Velocity { float X; float Y; };

int main()
{
    using namespace NGIN::ECS;

    Simulation game {SimulationConfig {.FixedDeltaTime = 0.0}};
    const EntityId ship = game.Spawn(Position {}, Velocity {6.0f, 2.0f});

    (void)game.Schedule(Update).Each(
        "Move",
        [](Position& position,
           const Velocity& velocity,
           const FrameInfo& frame) {
            position.X += velocity.X * static_cast<float>(frame.DeltaTime);
            position.Y += velocity.Y * static_cast<float>(frame.DeltaTime);
        });

    (void)game.Step(FrameInfo {.DeltaTime = 1.0});
    return game.Get<Position>(ship).X == 6.0f ? 0 : 1;
}
```

No entity base class. No component registration. The parameter types on
`Move` tell NGIN.ECS exactly what the system reads and writes.

## Why NGIN.ECS?

- **Plain types in, fast storage out.** Components are ordinary C++ objects,
  stored in archetype-based structure-of-arrays chunks.
- **Systems explain themselves.** `T&` means write, `const T&` means read, and
  explicit filters handle the rest.
- **A game loop is included.** `Simulation` owns schedules, fixed updates,
  resources, events, and time.
- **Parallelism is opt-in, not mysterious.** The schedule derives safe stages
  from declared access and can explain the resulting graph.
- **Low-level control stays available.** Use `World`, `Query`, `Schedule`, and
  typed chunk spans directly when you need them.

The mental model fits on four lines:

```text
World       owns entities and components
Schedule    describes work and ordering
Executor    runs compatible work
Simulation  owns the loop and connects everything
```

## Start Here

1. [Build your first world](docs/QuickStart.md) — a ten-minute walkthrough.
2. [Understand systems](docs/Systems.md) — reads, writes, filters, and commands.
3. [Run the simulation](docs/Simulation.md) — frames, fixed steps, and events.

Or jump straight to the [documentation map](docs/README.md) or
[API cheat sheet](docs/API.md).

## Add It To CMake

```cmake
find_package(NGINECS 0.4 CONFIG REQUIRED)
target_link_libraries(MyGame PRIVATE NGIN::ECS)
```

NGIN.ECS 0.4 requires CMake 3.20+, C++23, and NGIN.Base 0.1.x. See
[Installation](docs/Installation.md) for installed, source-tree, and NGIN
workspace setups.

## Version Notes

The supported artifact is a static library. Binary compatibility is not
promised before 1.0. Version 0.3 intentionally replaces the old `Scheduler`
API; existing users should follow the [0.2 → 0.3 migration](docs/Migration.md).

Version 0.4 keeps that programming model and adds persistent worker pools,
opt-in chunk-parallel `Each`, reservation APIs, and bounded frame profiling.

Headers under `NGIN/ECS/Detail` are implementation details.
