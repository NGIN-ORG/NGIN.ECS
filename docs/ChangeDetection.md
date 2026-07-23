# Change Detection

Change tracking is row- and component-granular. Each archetype component column
has parallel added and changed tick columns.

## Tick Rules

- Spawn marks each initial component added at `CurrentTick()`.
- Add marks the new component added at `CurrentTick()`.
- `GetMutable`, `TryGetMutable`, query write access, and `Set` mark changed.
- Existing component ticks survive migration and swap removal.
- `AdvanceTick()` sets `PreviousTick()` and increments `CurrentTick()`.
- Tick comparisons are unsigned-rollover safe for baselines within half the
  tick range.

Normal writes require no manual notification:

```cpp
world.AdvanceTick();
world.GetMutable<Position>(entity).X += 1.0f;

NGIN::ECS::Query<
    NGIN::ECS::Read<Position>,
    NGIN::ECS::Changed<Position>> changed {world};
```

Mutable acquisition may produce a false-positive changed result even if the
caller does not modify the value. This is deliberate; silent false negatives
are avoided.

## Added And Changed Filters

```cpp
NGIN::ECS::Query<
    NGIN::ECS::Read<Health>,
    NGIN::ECS::Added<Health>> newHealth {world};

NGIN::ECS::Query<
    NGIN::ECS::Write<Position>,
    NGIN::ECS::Changed<Velocity>,
    NGIN::ECS::Read<Velocity>> react {world, sinceTick};
```

All listed change filters must pass. Filters grant no data access on their own.
Direct queries default to `PreviousTick`; an explicit constructor tick
overrides it.

Each scheduler system receives its own last-successful tick as the query
baseline. A failed system does not advance that baseline, so its next
successful attempt can still observe work since its previous success.

`MarkChanged<T>(entity)` remains available when interior state changes through
an external owner without acquiring normal mutable ECS access.
