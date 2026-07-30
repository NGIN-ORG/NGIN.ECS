# NGIN.ECS

`NGIN.ECS` 0.2.0 is a compact, type-safe C++23 entity-component-system
library. It provides generational entity handles, archetype/SoA storage,
typed queries, deferred structural commands, row-level change detection, and
a deterministic serial scheduler.

The only runtime dependency is `NGIN::Base`. The supported 0.2.x artifact is a
static library; no stable binary ABI is promised before 1.0.

## Requirements

- CMake 3.20 or newer
- a C++23 compiler
- `NGINBase` 0.1.x

Release CI covers MSVC on Windows, GCC and Clang on Linux, and AppleClang on
macOS. Compiler extensions are disabled.

## CMake

Installed packages expose `NGIN::ECS`:

```cmake
find_package(NGINECS 0.2 CONFIG REQUIRED)
target_link_libraries(MyGame PRIVATE NGIN::ECS)
```

For source-tree integration:

```cmake
set(NGIN_ECS_BUILD_TESTS OFF)
set(NGIN_ECS_BUILD_EXAMPLES OFF)
add_subdirectory(path/to/NGIN.ECS)
target_link_libraries(MyGame PRIVATE NGIN::ECS)
```

See [Installation](docs/Installation.md) for install and NGIN package examples.

## First Program

```cpp
#include <NGIN/ECS/ECS.hpp>

struct Position { float X; };
struct Velocity { float X; };

int main()
{
    NGIN::ECS::World world;
    const auto entity = world.Spawn(Position {0.0f}, Velocity {2.0f});

    NGIN::ECS::Scheduler scheduler;
    (void)scheduler.AddSystem(
        "Move",
        [](NGIN::ECS::Query<
            NGIN::ECS::Write<Position>,
            NGIN::ECS::Read<Velocity>>& query) {
            query.ForEach([](auto row) {
                row.template Get<Position>().X +=
                    row.template Get<Velocity>().X;
            });
        });

    scheduler.Run(world);
    return world.Get<Position>(entity).X == 2.0f ? 0 : 1;
}
```

Mutable query and world access marks the component changed automatically.
Structural changes during iteration are recorded through `Commands`.

## Core Rules

- An `EntityId` is valid only in the `World` that created it.
- Query terms determine which component data a callback can access.
- Rows, chunk views, pointers, and references are callback-scoped and
  non-owning.
- Immediate structural mutation is rejected while a query is active.
- `Commands::Flush` applies a completed prefix if an operation fails, then
  empties and invalidates the buffer.
- The scheduler is serial and deterministic. Stages describe conflicts and
  barriers; they do not imply parallel execution in 0.2.x.
- A `World`, its queries, and its command application are single-threaded.

## Documentation

- [Ten-minute quick start](docs/QuickStart.md)
- [Entities and world lifecycle](docs/Entities.md)
- [Queries](docs/Queries.md)
- [Deferred commands](docs/Commands.md)
- [Systems and scheduling](docs/Systems.md)
- [Change detection](docs/ChangeDetection.md)
- [Component requirements](docs/ComponentRequirements.md)
- [Errors, invalidation, and threading](docs/ErrorsAndThreading.md)
- [Storage model](docs/Storage.md)
- [API summary](docs/API.md)
- [Prototype migration](docs/Migration.md)
- [Regression and EnTT comparison benchmarks](benchmarks/README.md)

## Compatibility

The documented 0.2.x source API follows semantic versioning. Patch releases do
not intentionally break documented usage. Detail headers under
`NGIN/ECS/Detail` are installed for template implementation needs but are not
compatibility surfaces. Source-breaking changes may occur in 0.3.0 with
migration notes.
