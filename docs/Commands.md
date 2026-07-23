# Deferred Commands

`Commands` records structural work without mutating active query storage.
Buffers are non-copyable and non-movable.

## Recording

```cpp
NGIN::ECS::Commands commands;

commands.Despawn(entity);
commands.Add<Health>(entity, Health {100});
commands.Set<Position>(entity, Position {2.0f, 3.0f});
commands.Remove<Velocity>(entity);
```

Operations apply in recording order.

## Deferred Spawn

```cpp
const NGIN::ECS::DeferredEntity pending =
    commands.Spawn(Position {}, Velocity {});

commands.Add<Health>(pending, Health {100});
commands.Set<Position>(pending, Position {4.0f, 5.0f});
commands.Flush(world);
```

The token belongs to that buffer and generation. It cannot be converted to
`EntityId`, used with another buffer, or retained after clear/flush. A command
cannot target a deferred entity before its spawn operation has completed.

## Flush

```cpp
commands.Flush(world);
```

Flush applies operations in order and destroys each payload exactly once.
Payload allocation preserves arbitrary supported alignment and never
byte-relocates a live operation. Move-only component values are supported.

If operation `N` throws:

1. operations before `N` remain applied;
2. the failing and remaining payloads are destroyed;
3. the record list is emptied;
4. all deferred tokens are invalidated;
5. the exception propagates.

This is the completed-prefix guarantee. The buffer is reusable after failure.
Calling `Flush` recursively or recording from operation application is rejected
with `std::logic_error`.

`Clear()` discards an unflushed buffer and invalidates its tokens without
touching a world. Whole-world clear is intentionally not a deferred command;
call `World::Clear` outside iteration or from an exclusive system.
