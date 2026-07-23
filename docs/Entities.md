# Entities And World Lifecycle

`World` owns entities, component storage, ticks, and type metadata. It is
non-copyable and non-movable.

## EntityId

`EntityId` is a small, trivially copyable generational handle:

```cpp
NGIN::ECS::EntityId entity = world.Spawn();
if (entity && world.IsAlive(entity))
{
    // The handle is live in this world.
}
```

Default construction yields `NullEntityId`. Equality, ordering, and
`std::hash<EntityId>` are supported. There is no implicit integer conversion.

`GetEntityIndex`, `GetEntityGeneration`, and `PackedValue` are diagnostic
helpers. Packed layout is implementation-defined and must not be persisted.
Generation exhaustion retires a slot instead of wrapping.

Handles are world-scoped. The packed value does not encode world ownership, so
cross-world misuse is invalid even when a coincidentally equal slot is live.

## Structural Operations

```cpp
const auto entity = world.Spawn(Position {}, Velocity {});
world.Add<Health>(entity, Health {100});
const bool removed = world.Remove<Velocity>(entity);
world.Despawn(entity);
world.Clear();
```

- `Spawn` returns a live handle after its complete row is constructed.
- `Despawn` is a no-op for a stale handle.
- `Add` throws if the entity is stale or the component already exists.
- `Remove` throws for a stale entity and returns `false` if the component is
  absent.
- `Clear` destroys all rows and invalidates every existing handle.

Structural operations can relocate storage and are rejected during query
iteration. Systems and callbacks use `Commands`.

## Component Access

```cpp
const Position* optional = world.TryGet<Position>(entity);
const Position& required = world.Get<Position>(entity);

Position* optionalWrite = world.TryGetMutable<Position>(entity);
Position& requiredWrite = world.GetMutable<Position>(entity);

world.Set<Position>(entity, Position {1.0f, 2.0f});
```

Mutable acquisition and `Set` mark the component changed. `MarkChanged<T>` is
available for interior mutation performed through another owner, but normal
writes do not need it.

Tags support presence and const access but no mutable data access.

## Statistics

`World::Stats()` returns:

- live entity count;
- archetype count;
- chunk count;
- estimated allocated chunk bytes.

The byte count covers chunk entity/component/tick capacity. It is a diagnostic
estimate, not a total process allocator measurement.
