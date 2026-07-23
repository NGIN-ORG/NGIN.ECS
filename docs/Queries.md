# Queries

A query is a non-owning view over one world. Its terms define both matching and
permitted component access.

## Terms

| Term | Match | Access |
| --- | --- | --- |
| `Read<T>` | requires `T` | `const T&` |
| `Write<T>` | requires `T` | `T&` |
| `Optional<T>` | does not require `T` | `const T*` |
| `With<T>` | requires `T` | none |
| `Without<T>` | excludes `T` | none |
| `Added<T>` | requires a recent added tick | none |
| `Changed<T>` | requires a recent changed tick | none |

`Added` and `Changed` are filters. Combine them with `Read` or `Write` to
inspect data:

```cpp
NGIN::ECS::Query<
    NGIN::ECS::Read<Position>,
    NGIN::ECS::Changed<Position>> changed {world};
```

Duplicate and contradictory declarations fail at compile time. Examples
include read/write, optional/required, with/without, and redundant with/access
terms for the same component.

## Row Iteration

```cpp
NGIN::ECS::Query<
    NGIN::ECS::Write<Position>,
    NGIN::ECS::Read<Velocity>,
    NGIN::ECS::Optional<Health>,
    NGIN::ECS::Without<Disabled>> query {world};

query.ForEach([](auto row) {
    Position& position = row.template Get<Position>();
    const Velocity& velocity = row.template Get<Velocity>();
    const Health* health = row.template TryGet<Health>();
    position.X += velocity.X;
    (void)health;
});
```

`row.Entity()` returns the live entity. `Get<T>` exists only for declared read
or write access. `TryGet<T>` exists only for `Optional<T>`. Acquiring write
access marks that row/component changed.

## Chunk Iteration

```cpp
query.ForEachChunk([](const auto& chunk) {
    for (NGIN::UIntSize index = 0; index < chunk.Count(); ++index)
    {
        const auto entity = chunk.EntityAt(index);
        auto& position = chunk.template Get<Position>(index);
        (void)entity;
        (void)position;
    }
});
```

Chunk access has the same compile-time constraints as row access. Filtered
logical indices are mapped to physical rows internally.

## Lifetime And Nesting

Rows and chunk views are non-copyable, non-owning, and callback-scoped. Do not
store a view, reference, or optional pointer after the callback. Structural
mutation is rejected while any query is active.

Nested read-only queries are supported. A mutable query cannot start while
another query is active. Callbacks may record `Commands` and flush them after
iteration.

## Baselines

A direct query defaults to `world.PreviousTick()`. Pass an explicit tick when a
different baseline is needed:

```cpp
NGIN::ECS::Query<NGIN::ECS::Changed<Position>> query {world, sinceTick};
```

Scheduled queries use that system's last successful run tick.
