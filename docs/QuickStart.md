# Ten-Minute Quick Start

## 1. Link The Library

```cmake
find_package(NGINECS 0.2 CONFIG REQUIRED)

add_executable(ECSQuickStart main.cpp)
target_link_libraries(ECSQuickStart PRIVATE NGIN::ECS)
target_compile_features(ECSQuickStart PRIVATE cxx_std_23)
set_target_properties(ECSQuickStart PROPERTIES CXX_EXTENSIONS OFF)
```

Source-tree integration can use `add_subdirectory`; see
[Installation](Installation.md).

## 2. Define Components

Components are ordinary values:

```cpp
struct Position { float X; float Y; };
struct Velocity { float X; float Y; };
struct Disabled {};
```

`Disabled` is an empty tag. Components do not inherit from an ECS base class.

## 3. Spawn And Access Entities

```cpp
NGIN::ECS::World world;
const auto entity = world.Spawn(
    Position {0.0f, 0.0f},
    Velocity {2.0f, 1.0f});

const Position& position = world.Get<Position>(entity);
Position& writable = world.GetMutable<Position>(entity);
writable.X = position.X + 1.0f;
```

`GetMutable` marks `Position` changed immediately. Use `TryGet` and
`TryGetMutable` when absence is normal.

## 4. Query Data

```cpp
NGIN::ECS::Query<
    NGIN::ECS::Write<Position>,
    NGIN::ECS::Read<Velocity>,
    NGIN::ECS::Without<Disabled>> moving {world};

moving.ForEach([](auto row) {
    auto& position = row.template Get<Position>();
    const auto& velocity = row.template Get<Velocity>();
    position.X += velocity.X;
    position.Y += velocity.Y;
});
```

The query declaration controls access. `Read<Velocity>` cannot produce a
mutable reference, and an undeclared component cannot be retrieved.

## 5. Defer Structural Changes

Queries reject immediate spawn, despawn, add, remove, and clear while
iterating. Record them instead:

```cpp
NGIN::ECS::Commands commands;

moving.ForEach([&](auto row) {
    if (row.template Get<Position>().X > 100.0f)
    {
        commands.Add<Disabled>(row.Entity(), Disabled {});
    }
});

commands.Flush(world);
```

A deferred spawn can be targeted before flush:

```cpp
const auto pending = commands.Spawn(Position {});
commands.Add<Velocity>(pending, Velocity {1.0f, 0.0f});
commands.Flush(world);
```

## 6. Run Systems

```cpp
NGIN::ECS::Scheduler scheduler;

const auto move = scheduler.AddSystem(
    "Move",
    [](NGIN::ECS::Query<
        NGIN::ECS::Write<Position>,
        NGIN::ECS::Read<Velocity>>& query) {
        query.ForEach([](auto row) {
            row.template Get<Position>().X +=
                row.template Get<Velocity>().X;
        });
    });

const auto disable = scheduler.AddSystem(
    "DisableFarAway",
    [](NGIN::ECS::Query<NGIN::ECS::Read<Position>>& query,
       NGIN::ECS::Commands& commands) {
        query.ForEach([&](auto row) {
            if (row.template Get<Position>().X > 100.0f)
            {
                commands.Add<Disabled>(row.Entity(), Disabled {});
            }
        });
    });

scheduler.After(disable, move);
scheduler.Run(world);
```

`Run` rebuilds a changed plan automatically, advances the world tick once, runs
systems serially, and flushes command barriers between stages.

The complete maintained programs are in `examples/QuickStart`,
`examples/ChangeDetection`, and the NGIN package consumer
`Examples/Hello.ECS`.
