# Systems And Scheduler

The 0.2.x scheduler is deterministic and serial. It derives access metadata
from typed parameters, validates explicit ordering, and groups systems into
diagnostic stages.

## Registration

```cpp
NGIN::ECS::Scheduler scheduler;

const NGIN::ECS::SystemId move = scheduler.AddSystem(
    "Move",
    [](NGIN::ECS::Query<
        NGIN::ECS::Write<Position>,
        NGIN::ECS::Read<Velocity>>& query) {
        query.ForEach([](auto row) {
            row.template Get<Position>().X +=
                row.template Get<Velocity>().X;
        });
    });
```

The scheduler owns the name and callable. Move-only captures are supported.
Names must be non-empty and unique.

Supported parameters are:

- `Query<Terms...>&` for declared component access;
- `Commands&` for structural work and a stage barrier;
- `ExclusiveWorld` through `AddExclusiveSystem` for unrestricted world access.

Other parameter types fail at compile time.

## Ordering

```cpp
scheduler.Before(load, simulate);
scheduler.After(render, simulate);
```

Explicit constraints can reverse registration order, including for conflicting
systems. Cycles throw a `std::logic_error` naming involved systems.

Read/read systems can share a stage. Read/write and write/write conflicts
separate stages. Structural and exclusive systems occupy isolated stages and
prevent later systems from moving before their barrier.

`Build()` performs eager validation. It is optional: registration and ordering
changes mark the plan dirty, and `Run()` rebuilds automatically.

## Execution

```cpp
scheduler.Run(world);
```

After validating the plan, each run attempt advances the world tick once.
Systems run in stage order and registration-stable topological order. Commands
flush at the end of each stage.

If a system throws, later systems do not run and the exception propagates.
Pending command payloads are destroyed. Earlier successful non-structural
systems retain the current tick as their last-successful baseline. A structural
system updates its baseline only after its command flush succeeds.

## Diagnostics

The scheduler exposes read-only diagnostics for:

- system count, names, IDs, and last-run ticks;
- dirty-plan state;
- stage count and stage membership;
- each system's read/write type IDs and barrier flags;
- explicit ordering edges.

Type IDs are diagnostic process-local values. Stages describe serial conflict
boundaries in 0.2.x; they are not a parallel execution promise.
