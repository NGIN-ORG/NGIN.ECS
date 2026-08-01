# NGIN.ECS Guides

You do not need to read these in order. Pick the route that matches what you
are doing.

## I Want To Build Something

1. [Quick start](QuickStart.md) — create a world, move entities, run a frame.
2. [Systems](Systems.md) — turn game rules into scheduled work.
3. [Simulation](Simulation.md) — add startup, fixed updates, resources, events,
   and parallel execution.

## I Need To Solve A Problem

| I need to… | Read… |
| --- | --- |
| create, inspect, or destroy entities | [Entities and components](Entities.md) |
| find entities with a particular shape | [Queries](Queries.md) |
| spawn or change entities from a system | [Deferred commands](Commands.md) |
| react only to new or modified data | [Change detection](ChangeDetection.md) |
| understand references, failures, or threads | [Safety rules](ErrorsAndThreading.md) |
| profile a slow frame or parallel system | [Simulation](Simulation.md#frame-profiling) |
| diagnose a component type error | [Component requirements](ComponentRequirements.md) |

## I Need Reference Material

- [API cheat sheet](API.md) — names and common signatures at a glance.
- [Storage model](Storage.md) — archetypes, chunks, relocation, and invalidation.
- [Installation](Installation.md) — CMake and NGIN workspace recipes.
- [0.2 → 0.3 migration](Migration.md) — direct replacements and behavior changes.
- [Benchmarks](../benchmarks/README.md) — methodology and current comparison data.

Most programs can include the complete public surface with:

```cpp
#include <NGIN/ECS/ECS.hpp>
```

Focused public headers include `World.hpp`, `Query.hpp`, `Commands.hpp`,
`Schedule.hpp`, `Simulation.hpp`, `Diagnostics.hpp`, and
`SystemParameters.hpp`. Do not include
headers under `NGIN/ECS/Detail` directly.
