# How Storage Works

You can use NGIN.ECS without knowing its storage internals. Read this page when
you are tuning data layout, investigating invalidation, or choosing component
boundaries.

## Archetypes And Chunks

Entities with the same set of component types share an archetype. Each
archetype stores rows in fixed-capacity chunks, with one contiguous column per
non-tag component.

For entities containing `Position`, `Velocity`, and the empty `Player` tag:

```text
entity IDs       E0 E1 E2 ...
Position         P0 P1 P2 ...
Velocity         V0 V1 V2 ...
Player           no data column
added versions   one column per component
changed versions one column per component
```

This structure-of-arrays layout lets a movement query stream through the two
columns it needs without loading unrelated component data.

Chunks target 64 KiB of entity, component, and version capacity. A row too
large for that target gets a one-row chunk. The added and changed columns
share a single allocation. Scheduled change filters can allocate extra storage
beyond this target. Each distinct `Added<T>` or `Changed<T>` filter costs eight
bytes per reserved row in chunks containing `T`. Systems share that storage.
`World::Stats().EstimatedStorageBytes` includes it.

## Structural Changes

Each entity slot stores a generation, a row number and a chunk pointer. The
chunk owns its index and points to its archetype. Moving a chunk within the
archetype only changes that index. The chunk's storage stays in place.

Spawn maps each argument to its sorted column once per component pack.
Each world caches the last resolved layout and each archetype caches its last
add or remove transition. Clearing the world discards those references.

For trivially copyable components, `SpawnBatch` fills one chunk at a time.
It reuses freed entity indices first, then allocates fresh indices and fills
each component and version column over the new range. Other batches construct
individual rows so a throwing copy can be rolled back safely.

Adding or removing one component changes a single position in the sorted
signature. NGIN.ECS first reserves a row and constructs any new component.
It then relocates retained values, destroys any removed value, publishes the
new location and fills the vacated row. Retained components use their
non-throwing relocation operation, so a migration can avoid expensive copies.

Existing change versions travel with their components. A newly added component
gets the current added version.

Removal uses swap removal: the last row may move into the hole. Entity
locations and all component/version columns move together. Excess empty chunks
are removed, while each used archetype retains one empty chunk for fast reuse.

Reserve predictable capacity before a loading spike:

```cpp
world.ReserveEntities(250'000);
world.ReserveArchetype<Position, Velocity>(250'000);
```

Reserved chunks stay allocated after despawn so the next population can reuse
them. `World::Clear` releases all archetypes and reservations.

If construction of the new component throws, the destination row is
discarded before any retained values move. The [component requirements](ComponentRequirements.md)
make relocation itself non-throwing.

## What Invalidates References?

Assume that spawn, batch spawn, despawn, add, remove, and clear can invalidate
all component pointers, references, rows, chunks, and spans.

In-place writes and `Set` do not change the row's structure, but query-derived
references are still callback-scoped and must not escape iteration.

## Query Plans

Queries cache matching archetypes and component-column positions. Creating a
new archetype or calling `World::Clear` advances the world's schema generation;
cached plans notice and refresh automatically. Both `Each` and explicit
`System` query parameters retain their plans between runs. Rebinding a
schedule to another world refreshes the plans and starts fresh change baselines.

Each column summarizes its latest additions and writes. Queries skip chunks
that cannot pass a change filter, then test individual rows in the remaining
chunks. Removing a recent row can leave a conservative summary until the next
write. Parallel iteration rebuilds a list of eligible chunks in reusable storage
on every run because occupancy can change without a new archetype.

Dense queries iterate physical rows directly. Typed chunk spans expose the
contiguous columns for high-throughput loops. See [Queries](Queries.md).

Types under `NGIN/ECS/Detail` implement this model. They may be installed
because public templates depend on them, but they are not public extension
points.
