# Migration From The Prototype API

Version 0.2.0 is the first supported release. Earlier names were prototypes and
are removed directly.

## Header And Skeleton

- Include `NGIN/ECS/ECS.hpp` for the complete user surface.
- The placeholder library-name and integer-parsing helpers no longer exist.
- Storage implementation moved to `NGIN/ECS/Detail` and is not a user API.

## Entities And World Access

- `EntityId` is now a strong value type. Use `GetEntityIndex`,
  `GetEntityGeneration`, and `PackedValue` only for diagnostics.
- Mutable access uses `TryGetMutable<T>` or `GetMutable<T>`.
- Mutable access and `Set<T>` mark changed automatically.
- Public raw archetype/debug access was replaced by `World::Stats`.
- Time methods use `CurrentTick`, `PreviousTick`, and `AdvanceTick`.

## Queries

- Use `Optional<T>` for optional read access.
- Use PascalCase iteration methods: `ForEach` and `ForEachChunk`.
- Access data with `row.Get<T>()` and optional data with `row.TryGet<T>()`.
- Query terms now enforce constness and declared access at compile time.
- `Added<T>` and `Changed<T>` filter rows but do not grant component access.
- Structural mutation during callbacks must be deferred through `Commands`.

## Commands

- Deferred spawn returns `DeferredEntity`, which later commands in the same
  buffer can target.
- Deferred whole-world clear was removed. Clear immediately outside iteration
  or use an exclusive system.
- Flush failure uses completed-prefix semantics and always resets the buffer.

## Scheduler

- Register systems with `AddSystem` or `AddExclusiveSystem`.
- Registration returns strong `SystemId`.
- `Run` rebuilds a dirty plan automatically; eager `Build` is optional.
- Use `Before` and `After` for explicit ordering.
- A `Commands&` parameter is a structural barrier. Unrestricted world access
  uses `ExclusiveWorld` in an explicitly exclusive system.
