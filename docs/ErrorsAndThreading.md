# Errors, Invalidation, And Threading

## Absence And Preconditions

Use non-throwing APIs for expected absence:

- `World::IsAlive`
- `World::Has<T>`
- `World::TryGet<T>`
- `World::TryGetMutable<T>`
- `World::Remove<T>`, which returns `false` when the component is absent

Throwing APIs use standard exceptions:

- `std::out_of_range` for stale entities, missing required components, and
  invalid IDs or indices;
- `std::invalid_argument` for duplicate components, foreign/expired deferred
  tokens, invalid ordering, and malformed storage requests;
- `std::logic_error` for active-iteration violations, reentrancy, scheduler
  cycles, and metadata collisions;
- allocation and component-construction exceptions propagate.

World component errors identify the operation, diagnostic component name, and
packed entity value. Internal invariant failures are programming errors, not a
recoverable control-flow API.

## State Guarantees

- Failed spawn publishes no entity or row.
- Failed add/remove destination construction leaves the source row valid.
- Failed replacement leaves the previous component alive.
- Despawn, compaction, and clear destroy each live component once.
- A failed command flush leaves its completed prefix applied, destroys the
  failing and pending payloads once, empties the buffer, and invalidates all
  deferred tokens.
- A failed system stops the run. Earlier successful systems retain their
  successful tick; the failing system does not advance its baseline.

## Invalidation

Structural operations are spawn, despawn, add, remove, and clear. They may move
rows or chunks and invalidate component pointers, references, rows, and chunk
views. Query views and data obtained from them are valid only during the
callback and must not be retained.

Non-structural component writes keep that component address stable for the
callback. Immediate world mutation is rejected while a query is active.
Nested read-only queries are supported; a mutable query cannot be nested.

## World Ownership

An `EntityId` belongs to the world that created it. Its packed value contains
only an index and generation, not a world identifier. Passing it to a different
world is invalid usage and is not guaranteed to be detected.

`DeferredEntity` belongs to one active `Commands` buffer generation. It expires
after clear, successful flush, or failed flush.

## Threading

`World`, `Query`, `Commands`, and `Scheduler` are single-threaded in 0.2.x.
Do not read or mutate one world concurrently, even through separate queries.
External synchronization may transfer exclusive ownership between threads.
Parallel stage execution is not implemented.
